# 0113 - Bringing record 0106's video core onto the release line

**State.** Proposed. Roadmap task 8.1, for rdc-usb-dos's Phase 9 (cameras, tasks 9.1 and 9.3). Answers the request of rdc-usb-dos's record 0036, section 12.

## What was read

- Record 0041 (the arrival of WINUSB 1.4-pre's `usbvideo.c` and of USBWIN 1.3's `uvc.c`, whose two changes it carries), record 0106 and issue 0008.
- `src/class/video/rdcuvdco.c` at this line and on the branch that built record 0106 (its 19 video commits after the line's common base).
- rdc-usb-core's `src/include/rdcuiso.h`: the isochronous interface that exists already; the core's audit of its gaps is only a list of defects found there.

## 1. What USBWIN 1.3 adds, and what is already here

- `uvc.c` (588 lines) is already placed: its GET_DEF probe start and its 48, 34 and 26 byte probe retry are in `rdcuvdco.c` (record 0041, section 3). Its UVC 1.0 to 1.5 descriptor reading (`bcdUVC` 1.5 sizes the probe, format index 18 is skipped below 1.5), YUY2, NV12 and Motion-JPEG are in the core and in `rdcuvdfm.c`. Nothing more is copied from it.
- `camjpeg.c` and `wincam.c` belong to rdc-usb-dos and are already placed there (`rdcuvwjp.c`, `RDCUCAM.EXE`); this lane copies no further file from USBWIN.
- So the work of this lane is integration, not arrival: the host-facing video core (record 0106) onto this line, then rdc-usb-dos's steps C2 to C4b.

## 2. The merge and its one real conflict

Record 0106's work was built before the line's release squash, so a plain merge conflicts in `rdcuvdco.c` (7 hunks), `rdcuvdtc.c`, the arrival range map `video-ranges.json` and the test script. The branch also carries unrelated storage and UAS commits; they are not taken.

The conflict is one change made twice. Issue 0008 (on this line) and the branch's bulk-failure commits both make a failed bulk transfer flag the frame, discard to a payload end and bound the discard. The branch's version is the later one: it adds the position proof after a bulk transfer the layer below accepted, the restart owed after a failure, the gap rule for a dry isochronous queue, and the piece reader's rules.

**Decision.** The 19 video commits are replayed in order. In every hunk where both sides implement 0008, the branch's form is kept and the line's issue-0008 cases in `rdcuvdtc.c` are kept as tests of the merged behaviour; a line case the merged code fails is a defect to fix in the code, never a case dropped. The range map is regenerated from the merged file and `scripts/arrival-video` checks run at 0 failures. The README index and the roadmap questions of both sides are kept (questions 1451 to 1455 beside 1458 to 1468).

## 3. Isochronous

The core queues on rdc-usb-core's existing isochronous interface (`rdcuiso.h`); record 0106's plan hands the host that interface's limits at the pipe's open. Nothing new is asked of rdc-usb-core. A gap its audit lists that bites the video stream is reported to that lane as a request, with a test here that shows it.

## 4. Questions

None new: questions 1451 to 1455 stand.
