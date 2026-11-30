# src/class/video

The video core (design record 0041; roadmap task 8.1): USB Video Class cameras (UVC 1.0, 1.1 and 1.5): their formats and frame sizes, the probe and commit that negotiate a stream, the isochronous setting or the bulk endpoint a stream runs on, and the payloads put together into frames kept triple buffered. On the class-driver contract (`src/include`; record 0041, section 7), moved off rdc-usb-core's interim seam record 0016's way; a draft, as the contract is; no host of a system builds it yet.

| File | What it is |
|---|---|
| `rdcuvdco.c` | The core: WINUSB 1.4-pre's `src/nt/src/usbvideo.c`, less the non-UVC cameras, with the probe of WINUSB 1.4-pre's `src/core/uvc.c` (GET_DEF defaults, set at 48, 34 and 26 bytes in turn) |
| `rdcuvdco.h` | The core's class table `RdcuVdClass`, its upward calls on an instance (`RdcuVdInfo`, `RdcuVdStart`, `RdcuVdStop`, `RdcuVdControl`, `RdcuVdGetFrame`) and the one call the host gives it, `RdcuVdFrameReady` |
| `rdcuvdio.h` | The structures and constants of the cameras' requests: the cameras, their formats, frames and intervals, what a start asks and answers, the frame's header, the processing unit's controls |
| `rdcuvdsm.c` | Not the core: the webcam front end's WDM file, the stream class minidriver of `rdcuvdu.sys` (record 0044, section 16), over the WDM host and the core, with the policy, the formats (`rdcuvdfm.c`) and the controls map (`rdcuvdpc.c`), the last two not yet in this tree; written after usb-wdm-free's `uvc98` (`uvcm1.c`, `uvcmini.c`, `uvcfmt.c`, `uvcwork.c`, `uvcport.c`, `uvcportn.c`) |
| `rdcuvdfl.c`, `rdcuvdfl.h` | Not the core: the webcam front end's request policy and ownership (record 0044, section 14), with no system header: which requests of the stream class are held, who owns each and a read's buffer at each point, cancellation and the release of each once; from usb-wdm-free's `uvc98` (`uvcown`, `uvcflow`) by `scripts/arrival-uvc98/flow-ranges.json` |
| `rdcucam.c` | The RDC camera viewer from CamCheck (record 0075), a Video for Windows application with preview, snapshots, a picture window and commands for guest readings. The x86 build uses subsystem 4.0 with no C runtime. |
| `rdcuvwjp.c`, `rdcuvwjp.h` | The viewer's operating-system-independent JPEG marker scanner and Huffman table insertion, checked by scripts/test-viewer.ps1 |

The core's three files arrived from WINUSB 1.4-pre by `scripts/arrival-video`, whose range map is where a change to them is made. The non-UVC cameras of Linux's gspca tables, the control device's request handling and the IOCTL codes did not come (record 0041, section 3).

It streams from an isochronous alternate over the lower edge's packets, each transfer as soon as possible, and from a bulk endpoint; a layer below with no isochronous route answers the start. Host tests: `scripts/test-video.ps1` (`docs/testing/video-core.md`); the webcam front end's policy, `scripts/test-videofl.ps1` (`docs/testing/video-flow.md`); the WDM file's, `scripts/test-videosm.ps1` (`docs/testing/video-sm.md`).
