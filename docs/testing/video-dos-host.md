# Video core for the DOS host (record 0106)

The video core ran on the Windows build host, with its fake class-driver host,
fake USB lower edge and scripted Video Class camera. The DOS host, a guest and
a physical camera were outside this reading.

## What was observed

- The default full-speed and high-speed queues kept their six transfers, and
  the lower edge's maximum transfer size reduced their packet counts as before.
  Allocation counts showed that the default queue and other plans that fit
  used the instance's table. For a 150 ms request, full speed queued 10
  transfers of 16 packets and high speed at one microframe queued 16 of 64. The tests also covered backoff at
  the transfer-size limit, a longer endpoint interval, zero and reserved
  intervals using the base service interval, the minimum transfer count and
  a queue request too large to multiply by 1,000 in 32 bits.
- With 3,072 bytes per microframe and a lower-edge limit of 21 packets per
  transfer, a 320 ms isochronous request allocated 40, 16, 16 and 64
  transfers for host limits of 40, 16, 0 and 200 respectively. A 100 ms
  request with a limit of 40 allocated 39 transfers. A limit of two held
  both a 320 ms request and the default queue to two transfers. Every plan
  reported 21 packets per transfer and the duration of the allocated queue.
  Both host runs passed 14,843 checks and caught the four altered copies
  that ignored the host limit, skipped the ceiling, used the ceiling for
  zero, or returned the default after exhausting the packet size.
- The plan saw the committed format, interval and payload chosen by the
  camera, the open pipe, three frame buffers and nine allocated transfers when
  the tenth transfer allocation failed. The plan ran in work context outside
  the lock and before the first submit. On refusal the alternate returned to
  0, the pipe closed and the stream allocations were freed. A second start
  succeeded. Failure to allocate the larger plan's table selected alternate
  0, closed the pipe and freed all stream allocations. A stop with a kept
  transfer retained the instance, table and buffers. The bulk queue kept its
  original figures. When the queue's duration exceeds the public field, the
  reported microseconds saturate at the largest ULONG.
- A transfer in slot 15 completed early and waited for its predecessor.
  Work retried a refused resubmit in slot 14. In a separate case, Stop
  stalled while Work held the resubmit scan open and the table and pipe
  stayed live. Stop closed the pipe and freed the stream allocations after
  Work finished the scan. Device-reset restore gave all
  16 transfers again after reset. A refused restore plan let the reset
  succeed, and the reset end closed the unused pipe. A refused Work recovery
  also left the stream stopped. In both cases a second reset left the stream
  stopped and an explicit start succeeded.
- Host settings answered busy during a reset, with the stream running, with
  its pipe still open after a refused close, and with a kept transfer. They
  answered gone once detach began.
- Piece reads copied the held frame byte for byte while newer frames completed.
  The first slice carried the whole frame's metadata. The reader gave up its
  hold at end of frame, on a fresh offset zero, and across stop and start.
  A missing header at offset zero or a missing output for a nonzero size
  answered parameter error. A short uncompressed still frame and frames
  with packet losses sent no ready notification and left the last good frame
  ready. Motion-JPEG frames missing SOI or EOI were skipped. An EOI just outside
  the last 64 bytes was skipped and padding after an EOI in range was removed.
  A short bulk transfer reported as an error spoiled the current fill, and
  the next intact FID delivered a clean frame. The default reader gave
  the frame damaged by a failed transfer or a short-transfer error flagged,
  and flagged the frame after the gap too. The Windows front end drops flagged frames and copies Motion-JPEG
  frames that fit its negotiated format and destination.
- The bulk camera model sent packets from a generated H264 byte stream with
  a cursor that survived pipe close and open. Continuation bytes included
  header-shaped data with a toggled FID and EOF and complete one-pixel JPEG
  images. A camera either moved to a new frame after halt clear and commit,
  or kept its cursor.
  The tests ran 180 failure cases and 20 stop and start cases. They used
  constant headers and headers with PTS and SCR only in each frame's first
  payload. They varied the payload size, the use of short packets and ZLPs,
  the failure position, and the number of packets consumed by the failed
  transfer. The failure positions coincide for an unsplit payload. Every
  frame read matched the camera's bytes and carried clean flags. Delivery
  resumed within 24 transfers when the core proved alignment. The variable
  headers with no short packets gave no frame after failure. The stop and
  start cases also checked the first frame after reset. Every case checked
  the first frame after attach.
- The camera sent a packet after the lower edge accepted the first submit
  and before it refused the second. The next start discarded the
  continuation and gave complete frames after proving alignment.
- The camera sent six frames per run, each with three full payloads and
  a short final payload. With committed payloads of 1,536 or 2,560 bytes
  and transfers of 1,024 bytes, every frame was delivered in order and
  matched the model byte for byte. The error count stayed at zero.
- A held EOF completed its frame when the last 512 bytes of the payload
  shared a transfer with the next frame's header. The next frame arrived
  without error with the exact optional-field length or with the learned
  length and fewer optional fields. Both a full completion and a completion
  ending in a short packet passed.
- A header with an invalid spill length in the same positions caused the
  next frame to be withheld and counted once. After the full completion the
  search needed a later short packet to prove alignment even though two
  transfer starts matched the header shape and toggled FID. Complete
  frames followed on the same pipe. Extra bytes beyond the committed size
  that resembled another frame with an invalid spill length produced no
  frame.
- A failed bulk completion woke Work and its transfer stayed off the queue.
  A pending retry scan also left the failed pipe alone while a control held
  the stream. The test consumed the first wake inside the control. Releasing
  ownership woke Work again. A second loss before proof waited until 10 ms
  after the first restart. Work reported the deadline and retained it on an early pass.
  An in-progress fill, a held EOF and an empty fill each counted one error
  on failure. The second loss and the discarded FID left the count at one.
  Proof cleared the deadline for the next failure.
- Halt clear ran once before close on each ordinary piece-mode bulk stop.
  No halt clear was sent when Pieces was zero, on isochronous streams or
  during the device reset. A refused halt clear was consumed and Stop still
  closed the pipe and answered success. A failed bulk completion during
  the halt-clear wait did not resubmit, wake Work or count an error. Stop
  cleared the halt and closed the pipe.
- A peer's device reset ran to completion during the halt-clear wait. The
  pipe reset found the handle invalid. Stop selected alternate 0 through
  the lost-pipe path and freed the stream buffers. Work left the stream
  stopped.
- A peer reset on a second thread stalled during the host plan. A semaphore
  handoff let the plan return with the pipe still open. Start answered busy,
  or the plan's status if it refused. The reset and Start released the pipe
  and its allocations. When a peer reset interrupted GET_DEF, SET_CUR of
  the probe, GET_CUR, SET_CUR of the commit, or the bulk pipe open, Work
  woke again after releasing the stream and the next pass restored it.
  A failed reset and a refused plan each left a stoppable stream.
- After the plan returned with the new pipe open and empty, a peer reset
  marked that pipe lost before the first submit. The restart failed with
  `RDCUCL_E_GONE`. In a separate case the probe's GET_CUR returned
  `RDCUCL_E_IO` while the peer reset was active. In both cases Work
  restored the stream after the reset and the first frame was clean.
- A gate raised before ResetBegin refused a restart and left it wanted.
  When the reset arrived, it restored the stream immediately. With no reset
  callback, Work honored the 10 ms deadline and restarted once the gate
  lifted. A continuing refusal set another deadline. A lower-edge refusal
  status also left a retry. A plan returning busy or refused ended recovery.
  With the default host settings, a second reset at Work's ownership
  handoff left a fresh mark. Work used it to restore the wanted stream.
  A recovery taken by ResetEnd left Work no duplicate restart.
- A reset interrupted a bulk start after pipe open. The old start did not
  mark the new reset generation, and the first frame after reset arrived.
- A failed isochronous pipe open followed by a failed alternate-0 select
  left Work a timed retry. Work selected alternate 0 with no host call.
  The case ran twice, once with `QueueMs` as the only host setting and once
  with `XferMax` as the only host setting. Each enabled the retry.
  The `host-settings-xfermax-ignored` altered copy failed three checks on
  each compiler, and both compilers caught all 257 altered copies.
- A short-transfer error between 512-byte transfers cleared the remainder
  of a 1,536-byte payload. Header-shaped bytes after a malformed split
  header stayed in the continuation. The next real EOF retired the lost
  frame. A full request that ended on a short packet left no payload
  remainder. The continuation case changed the fake endpoint's packet size
  between completions to exercise that decision.
- Fixed-FID bulk and isochronous cameras lost a middle, EOF or first payload.
  The loss counted once. The next complete frame after an intact EOF
  arrived with the same FID. The cases repeated after Stop and Start.
  A new stream cleared the previous stream's open loss run and error count
  mark.
- The MSVC host run before the fixes reported 1,499 checks and 15 failures.
  The new allocation checks caught the table allocation on the default path.
  The piece reader cases caught the frame delivered across the bulk loss.
- Before payload resynchronization and empty-frame cleanup, the MSVC host
  run with the two new cases reported 1,535 checks and three failures.
  The false header replaced the previous ready frame and shifted the sequence
  of the next frame. The empty fill passed its error to the next FID, so the
  complete frame was dropped.

- Before the piece-mode EOF and FID loss fixes, the MSVC host run reported
  1,579 checks and six failures. The empty isochronous EOF spoiled the
  next frame. The bulk stream published the damaged FID, and both streams
  published further payloads with that FID after its EOF. The following good
  frame then had the wrong sequence number in both streams.

- Before the open loss run fix, the MSVC host run reported 1,627 checks
  and four failures. Both tests of a loss spanning two FIDs published
  incomplete frame B and advanced the sequence of the frame after B.
  The single middle-packet loss case already passed and checks that
  a loss followed by intact headers on the same FID stays within that FID.
  A separate MSVC build with the same-FID clear removed reported eight
  failures, including the single-loss case's check that B was delivered.

- Successful nonempty isochronous packets and bulk completions with
  header lengths below two or beyond the bytes received spoiled their
  H264 frame. The following frame was delivered with clean flags.
- A peer reset after the streaming pipe opened caused Start to return
  busy without calling the plan. The pipe and its buffers were gone
  after unwind, alternate 0 was selected, and Work left the stream stopped.
- Plan refusal returned the plan's status even when alternate 0 was
  refused. Work selected alternate 0 without another host call. An early
  Work pass preserved the retry deadline, and a further refusal scheduled
  another attempt 10 ms later.
- An H264 frame with a two-byte header declaring PTS, SCR or both was
  withheld in piece mode. The next frame with complete optional fields was
  delivered with clean flags. The Windows reader delivered the original
  H264 bytes across the two-byte header declaring PTS.
- An empty still with lost isochronous packets or a bulk short-transfer
  error counted once at EOF. The following FID toggle left the count
  unchanged and delivered a clean frame. A damaged nonempty still also
  counted once. An empty bulk fill without EOF counted at the FID toggle.
- Piece reads returned consecutive frames with sequences FFFFFFFFh, 0
  and 1, each once. A frame pending after a simulated full sequence cycle
  had the same sequence as the previous read and was also delivered once.
- With the new cases and the pre-fix core, MSVC reported 1,749 checks and
  23 failures spanning all five cases. The test build seeded the frame
  sequence to reach wrap.
- With the optional-header, empty-fill accounting and repeated-sequence
  cases and the pre-fix core, each compiler reported 1,820 checks and
  15 failures. The altered copies caught all three regressions and a
  separate double count at EOF and the FID toggle.
- With the partial start and uneven payload cases and the original core,
  MSVC 6.0 reported 7,245 checks and 51 failures. The original core
  published incomplete frames after a partial start and after a payload
  overrun. On each compiler, the altered copies reported three failures
  for the late start mark, 48 for the ignored overrun and two for using
  the spacing proof with an uneven payload.

- With the new cases and the pre-fix video core, MSVC 6.0 reported 7,393
  checks and 120 failures. These included failures to deliver frames
  across the committed boundary and to select alternate 0 after the peer
  reset in the halt-clear wait. The altered copies reported 119 failures
  for discarding a matching tail, five for bypassing the shape check,
  123 for counting the whole completion against the next payload, and
  one for omitting the lost-pipe recheck, on each compiler.

## Assertions changed for the bulk restart rule

- `TestBulkLoss` keeps the piece-mode short-error assertions, including
  the prior ready frame, the sequence and bytes on the next FID, and the
  next header being read at the payload boundary. Hard-error piece-mode
  assertions moved to the restart tests. Both legacy assertions still read
  the damaged frame across the failed middle transfer.
- `TestBulkLossBoundary` reads the prior good frame before Work because
  restarting replaces the frame buffers. A short tail on the failed pipe
  leaves the restart owed. A short tail on the restarted pipe is dropped
  and establishes the boundary. The first subsequent FID stays lost and
  its toggle delivers the next frame with clean flags and the next sequence.
- `TestFrameBasedLoss` checks the prior ready H264 frame before recovery
  in the bulk case. The short tail on the restarted pipe proves alignment,
  B's intact tail and EOF give no frame, and the next FID gives the original
  expected bytes and sequence. The isochronous case still checks the same
  loss run on its existing pipe.
- `TestFullSplitBulkLoss` keeps the check that full completions on the
  failed pipe give nothing. After Work reopens the pipe it withholds an
  early candidate, a padded-length mismatch and matching same-FID headers.
  A correctly spaced match that toggles FID delivers the expected bytes,
  clean flags and sequence.
- `TestBulkLossEmpty` and the bulk case of `TestLossAfterEof` still use a
  short-transfer error to end the payload. Both transports in
  `TestLossAfterEof` now require the complete frame on the damaged FID
  after its intact EOF. They also check one error for the loss and the
  following FID's next sequence number.

## Earlier build host results

The earlier core and front-end suites ran with MSVC 6.0
and Open Watcom 2. The unaltered suites had zero build warnings and zero
failures. Counts are per compiler.

| Script | Checks | Altered copies caught |
|---|---:|---:|
| `test-video.ps1` | 12563 | 192 of 192 |
| `test-videofe.ps1` | 96 | 28 of 28 |
| `test-videofl.ps1` | 2224125 | 25 of 25 |
| `test-videopc.ps1` | 154 | 42 of 42 |
| `test-videosm.ps1` | 583 | 59 of 59 |

- The new tests built against a copy of the unfixed core gave 6,701 checks
  and 581 failures per compiler. The failures included the camera's frame
  and restart checks, missing wake or resubmit suppression, pacing and
  error counts, halt clear, plan lifetime and reset during recovery.
- The updated host tests against the committed pre-correction core gave
  12,655 checks and 282 failures per compiler. They caught strict spill
  parsing, delivery and counting after EOF, the lost second-reset mark,
  and the restart dropped before ResetBegin. The altered copies also
  caught regressions in the existing wake, cleanup, split payload and
  restart rules.
- The first-submit and GET_CUR cases on the pre-fix core reported 12,550
  checks and two failures per compiler. Both failures were streams that
  stayed stopped after reset. The `restart-status-clears-restore-want`
  altered copy put back the old condition.
- The full `test-contract.ps1` run compiled 15 headers and caught all five
  planted clashes. It passed 4,549 checks and caught all 216 altered copies
  per compiler. The updated `op-reset-unmarked` copy matched the post-wait
  pipe check and failed two checks on each compiler.
- The NT 4.0 DDK x86 compile-only leg of `test-video.ps1` ran with
  MSVC 6.0. It and the WDK 7.1 amd64 leg each compiled `rdcuvdco.c`
  and `rdcuvdfm.c` with warnings treated as errors. All four compiles
  reported `ok`. The `test-videosm.ps1` kit check compiled `rdcuvdsm.c`
  against the Windows 2000 DDK without warnings and checked its 58 externals
  against the image's symbols, both Windows 98 lists and the Windows 98
  DDK's STREAM.LIB.
- `test-viewer.ps1` with MSVC 6.0 passed 58 JPEG and snapshot checks
  and four render checks. The JPEG suite caught disabled insertion with five
  failed checks in the altered copy.
- `video_arrival.py check` passed with four source files, 14 ranges,
  154 mapped edits, zero differences and zero failures. Its self-test
  passed 28 shared cases with zero failures and reported zero additional
  failures for video.
- `check-lists.ps1` passed the provenance check and checked 74 ticked
  tasks. Each changed or added text file was verified as ASCII with CRLF.


## Isochronous gaps and bulk alignment corrections

- Six resubmits were refused during an isochronous JPEG or H264 frame.
  Work ran 10 ms later. The frame across the gap was withheld and counted
  once. The next frame was given with clean flags and matching bytes.
- A later ASAP placement marked a gap with six transfers still queued.
  Steady and wrapping placements gave each frame. A one-microframe
  transfer allowed the next placement one frame later. The tests also
  covered an unknown placement and the first transfer after device reset.
  The fake lower edge already reported the placed ASAP frame in 1 ms units
  at completion. The video fixture used its packet hook to supply selected
  placements or preserve the submitted unknown value.
- A missing packet before the first intact header damaged one frame.
  The first intact header closed the loss run. The next FID was given.
- Picture bytes satisfied the bulk two-header rule at a false boundary.
  A malformed header there reopened the search on the same pipe. The
  true headers gave a frame with matching bytes and clean flags.
- During a gated retry and an owed reset restore, piece reads and host
  settings answered busy. The whole-frame reader answered parameter error
  while stopped. The default host gave the first bulk frame after a
  stop and start.
- The tests also read the state of a held EOF and FID after a short error,
  retry state after an explicit start and reset, and the alternate-0
  retry gate during device reset.

The corrected unaltered suite passed 12,988 checks with zero build warnings
and zero failures on MSVC 6.0 and Open Watcom 2. The same tests against
the pre-correction core reported 31 failures on each compiler. That copy
included only the test state reader from the correction. Both compilers
caught all 227 altered copies. The NT 4.0 DDK x86 and WDK 7.1 amd64
compile legs built both core files with warnings treated as errors.

The arrival check passed for four source files, 14 ranges and 155 edits
with zero differences. Its self-test passed 28 shared cases and reported
zero additional video failures. The list and provenance checks passed
with 74 ticked tasks.


## Bulk start and transfer failure corrections

- The fake camera resumed its stream during device reset with an open pipe
  and no queued transfers. The host stopped it before Work ran, started it
  again and read the first frame. The existing case still required a proof
  after the first submit was accepted and the second was refused. When the
  first submit was refused, the next start gave the first frame without
  alignment proof. A peer reset also began after the lower edge accepted
  the first submit and before it returned. The reset drained that transfer
  and the next start gave the first frame.
- An explicit start disarmed the old bulk retry deadline before the first
  transfer was accepted. After the clock wrapped, Work recovered from a
  failure on the new stream immediately.
- After the host's Stop and Start, a bulk failure before alignment proof
  incremented Errors. A second failure before proof and the withheld
  frame left the count unchanged. A failure after proof incremented it
  again. A later explicit start cleared the previous failure's count mark.
  The first start during device-reset restore also cleared the mark, so the
  first bulk failure after reset counted again.
- Stop and Start cleared the search's prior candidate and spacing count
  in the whole-transfer and split-payload cases. Each new start proved
  alignment using its own two headers. Separate altered copies kept the
  old candidate and the old spacing count.
- Contiguous one-microframe transfers started in the same 1 ms frame and
  gave the spanning frame intact. An altered copy that required the next
  start frame to equal the rounded-up prediction lost that frame.

With the new tests and the committed pre-correction core, MSVC 6.0 and
Open Watcom 2 each ran 13,048 checks with six failures and zero build
warnings. The failures covered first-frame delivery after reset restore
and error counting after the host's Stop and Start.

The deadline case on the committed core reported two failures out of
13,086 checks on each compiler. With the correction, `test-video.ps1 -NoMutants`
passed 13,086 checks with zero failures and zero build warnings on MSVC 6.0
and Open Watcom 2. The NT 4.0 DDK x86 and WDK 7.1 amd64 compile legs each
built `rdcuvdco.c` and `rdcuvdfm.c` with warnings treated as errors.

The suite registers 237 altered copies. Each compiler caught all six
selected copies, including the four for these cases and the two whose
edit fragments moved with the start change.

The arrival check passed for four source files, 14 ranges and 155 edits
with zero differences. Its self-test passed 28 shared cases and reported
zero additional video failures. The list and provenance checks passed
with 74 ticked tasks.

The default reader's handling of a failed bulk transfer (issue 0008) is run
again with no host settings: the line's cases (flagged damaged frame, the
bounded discard, short-error handling, the halt cleared once at stop, a peer
reset during stop, isochronous gap flags) drive the default reader as they
drove it before the merge, beside the piece reader's cases. The suite ran
13,976 checks with zero failures and zero build warnings on MSVC 6.0 and
Open Watcom 2, and each compiler caught all 252 altered copies, among them
the fourteen of the default reader's discard, flag and halt rules. The arrival
check of the video range map reported 0 failures.

## A bulk camera with 32,768 byte payloads

`TestUvcBulkFrame` in `tests/host/rdcuvdtc.c` drives the usb-uvc test camera's bulk stream as the DOS reading
saw it: a 32,768 byte payload size, a 12 byte header (EOH, SCR and PTS) in every payload, a toggling frame
ID, the end bit in the last payload of a frame, a first payload that ends on no short packet. Two frames, the
test camera's 640 x 480 YUY2 (19 payloads) at transfer limits of 32,768, 20,480 and 4,096 bytes, and a 160 x 120
YUY2 frame descriptor (38,400 bytes, two payloads) at 32,768, 20,480, 16,384 and 4,096 bytes: three frames
arrive from the first start, each with every payload's data and no header byte. The core passes all of them,
so the usb-uvc bulk YUY2 reading that gets no frame in a guest (rdc-usb-dos, `docs/testing/dos-host-camera.md`)
is not the core's reassembly of such frames.
