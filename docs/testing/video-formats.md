# The webcam's other uncompressed formats, on the build host

Readings of design record 0044, sections 20 and 21 (roadmap task 8.5): the format table and the conversions to RGB24 of `src/class/video/rdcuvdfm.c` for UYVY, NV12, I420 and Y800 beside YUY2 and MJPEG, the format parts of the WDM file `src/class/video/rdcuvdsm.c`, their host tests and the image's build. Host-only: no system, no camera, nothing in a guest; the guest reading is task 8.5-R, owed.

## What was run

- **This repository:** branch `wt/camfmt`, the commits that add section 20 and this record, with `wt/camhold`'s fix of the image's hold merged (record 0044, section 20.8). rdc-usb-core's `rdcutypes.h` from its sibling checkout.
- **`scripts/test-videofe.ps1`** (`tests/host/rdcuvdtf.c` with `rdcuvdfm.c`), MSVC 6.0 and Open Watcom 2, rebuilt; single readings.
- **`scripts/test-videosm.ps1`** (`tests/host/rdcuvdtw.c` with `rdcuvdtx.c`, `rdcuvdsm.c` and `rdcuvdfl.c`, and its kit compile of `rdcuvdsm.c` against the Windows 2000 DDK's headers), MSVC 6.0 and Open Watcom 2, rebuilt; single readings.
- **`scripts/build-video.ps1`**: `rdcuvdu.sys`, x86, MSVC 6.0 with the Windows 2000 DDK, its imports held to `scripts/imports/rdcuvdu.imports` and both Windows 98 lists.
- **gcc 32-bit in WSL**, while the code was written: both tests (`-m32`; the format test `-std=c89 -pedantic -Wall -Wextra`, the WDM file's test with the flags `docs/testing/video-sm.md` names) and the format test's 25 altered copies, the same results as below.

## Results

| Test | Compiler | Checks | Failures | Build warnings | Altered copies caught |
|---|---|---|---|---|---|
| `rdcuvdtf` | MSVC 6.0 | 84 | 0 | 0 | 25 of 25 |
| `rdcuvdtf` | Open Watcom 2 | 84 | 0 | 0 | 25 of 25 |
| `rdcuvdtw` | MSVC 6.0 | 443 | 0 | 0 | 47 of 47 |
| `rdcuvdtw` | Open Watcom 2 | 443 | 0 | 0 | 47 of 47 |

The kit compile: `rdcuvdsm.c` with no warning, 56 external symbols, each the image's, in both Windows 98 lists or the Windows 98 DDK's `STREAM.LIB`. The build: exit 0, `rdcuvdu.sys` within its import list and both Windows 98 floors.

Two of the format test's altered copies, the RGB24 row's overflow left unchecked in the YUY2 conversion and in the others, fault rather than fail a check (exit -1073741819 with MSVC 6.0, -1 with Open Watcom 2): the conversion then writes past the read, which is what the check prevents; the script counts a fault as caught.

## What the tests hold

- **The table** (`rdcuvdtf`): record 0044, section 20.7's first item: the camera of NV12, YUY2, Y800, UYVY and I420 and its fourteen entries, the Y800 and colour cases, the refused frames of each format, the bound, the match, and each conversion against hand-worked frames byte for byte (section 20.4's reference values) with each refusal.
- **The WDM file** (`rdcuvdtw`): section 20.7's second item, on a camera of NV12 and Y800: the ranges' subtypes, compressions, bit counts and bytes, three opens refused, an NV12 frame copied and a frame of another format not given, RGB24 converted from NV12, Y800 opened; and the driver object given to the adapter for the image's hold at `DriverEntry`.

## Not read

Any system, stream class, `ksproxy.ax`, codec or program: whether each format is drawn is section 20.2's reading of the media's INFs and inference, not a run. The conversions' speed on the processors of these systems. Task 8.5-R is the guest reading.
