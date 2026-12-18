# Issue 0008. Failed bulk video transfers can leave damaged frames unflagged

**Status** Fixed in the video core and checked by host tests. No guest or
camera reading.

## Observations

- Found by reading the code. There was no field report.
- The host test reproduced a damaged MJPEG frame with its error flag
  clear after a failed bulk transfer. A failed packet could also leave
  the next frame unflagged after an isochronous gap.

## Cause

The core ignored an unsuccessful bulk completion and kept the old
payload length and deferred end bit. The Stream Class front end drops
frames with either error bit set. It could pass the damaged MJPEG frame
to the program because the core left those bits clear.

The arrived WINUSB 1.4 code has the same behaviour. In its
`usbvideo.c`, `XferDone` gives a bulk transfer to `BulkData` only
when its status is `USB_OK` and does nothing otherwise. `Payload`
ends a frame at a frame ID toggle with no mark for lost payloads.

## Change

The core flags the frame and forgets the interrupted payload. It
discards bulk data until it sees a payload end or has discarded one
frame buffer's worth of bytes. A short-transfer error already proves
the payload ended. On either transfer type, if the first intact header
after a loss toggles the frame ID, the core flags the new frame too.
See [record 0041, section 7](../design/0041-video-core-arrival.md#7-the-move-onto-the-contract)
and the [host tests](../testing/video-core.md#failed-video-transfers).

## Open limits

- After a bulk failure other than a short-transfer error, the stop
  requests a pipe reset to clear the endpoint halt before closing a
  live pipe. A host stack that keeps the pipe halted gives no frames
  until the halt is cleared. The core resubmits each transfer as it fails
  during streaming, as before and as WINUSB 1.4 does. The behaviour of
  Windows' stacks after the error has yet to be read.
- A first failure that completes while the stop is already closing the
  pipe comes too late for the pipe reset. On a host stack that keeps
  the pipe halted, the next start then gives no frames until one more
  stop and start.
- If a failure consumed part of a payload and the camera never ends a
  payload short, the discard can end away from a payload boundary.
  Frame delivery can resume when continuation bytes look like a header.
  Damaged frames can still arrive with the error flag clear, as before.
- When a payload ends at the camera's committed maximum inside a
  transfer with no short packet, the start of the next payload can be
  cut off with no error flag. The core drops bytes past the committed
  maximum because a camera may send more than it committed to. This
  behaviour predates the change.

## What would close it

Task 8.1-R in the [roadmap](../roadmap.md#phase-8---video) tracks the
guest reading. Read a failed bulk completion in a guest with a camera.
Check that the program skips the damaged frame and receives clean
frames again when the pipe continues. Check the halt case through a
stop and start.
