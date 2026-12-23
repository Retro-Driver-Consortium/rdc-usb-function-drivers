# Issue 0008. Failed bulk video transfers can leave damaged frames unflagged

**Status** The default reader's handling of a failed bulk transfer, the
piece reader's recovery and the isochronous loss flags are checked by
host tests. No guest or camera reading.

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

The default reader, which a host that sets no host settings runs (the
Windows stream front end `rdcuvdu.sys`), handles a
failed bulk completion as follows. The frame being assembled is flagged
damaged and the end-of-frame bit deferred from a split payload is
cleared, along with the bytes still owed to that payload. The rest of
the failed payload is discarded: the discard ends at the first short
completion or the first completion that is not a whole number of
packets, and a camera that never sends one is bounded by the frame
allocation. A short-transfer error ends the payload without a discard.
The frame after the gap is flagged too when the frame ID toggles after
the loss, because the loss may have taken its first payloads. A halt
left by a failed transfer is cleared when the stream stops, once, before
the pipe closes; a failure that completes while the stream is stopping
sets the same mark and the stop clears it. If a peer device reset invalidates the pipe during that
operation, stop selects alternate zero without using the old handle.
An ordinary stop with no failure does not clear the halt.

With the piece reader enabled (a host that asks for pieces, record
0106), a failed bulk completion counts the interrupted frame as damaged
and stops delivery from that pipe. Work clears the halt and restarts the
wanted stream. Delivery waits for position proof. A short completion
establishes the next payload boundary, and the first frame ID seen
after that boundary is withheld. Without a short completion, matching
headers at the committed payload spacing must show a frame ID toggle
before delivery resumes. A byte count alone gives no position proof. A
short-transfer error ends the payload and clears any deferred
end-of-frame bit without restarting the pipe. The piece reader
withholds damaged frames. Stopping a bulk stream in piece mode always
clears the halt before closing the pipe.

On an isochronous packet loss, both readers mark the current frame
damaged. If the first intact header toggles the frame ID, the new frame
is marked damaged too. The default reader delivers damaged isochronous
frames flagged.

See [record 0106](../design/0106-video-core-for-the-dos-host.md) and
[record 0113](../design/0113-video-core-merge-for-the-dos-host.md).

## Open limits

None known. The default reader's behaviour is held by the host tests of
the line's cases, run with the default reader, and by the altered copies
of `scripts/test-video.ps1`.

## What would close it

Task 8.1-R in the [roadmap](../roadmap.md#phase-8---video) tracks the
guest reading. Read a failed bulk completion in a guest with a camera.
Check that the program skips the damaged frame and receives clean
frames again when the pipe continues. Check the halt case through
recovery and through a stop and start.
