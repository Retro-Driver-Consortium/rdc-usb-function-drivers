# Camera viewer readings

Design record 0075, roadmap tasks 8.6 and 8.6-R.

## Release 1 rename and host readings

scripts/build-viewer.ps1 built the unsigned x86 rdcucam.exe at GUI
subsystem 4.00 with MSVC 6.0. The compiler and linker produced zero
warnings. The 79 static imports matched scripts/imports/rdcucam.imports
exactly. scripts/test-viewer.ps1 passed 58 JPEG and snapshot checks and
four render checks. Its disabled-insertion test caught five failures.

## Initial build and host readings

Build inputs are from commit
2ac945a4aa3a67fc4b3589e7cff7bfd3abc965a9. The readings were repeated at
commit b539933565002c0c7fed9ad166b0947257610bdc, with identical build
inputs.

Read on Windows x64 (build 26300) with MSVC 6.0 (`cl` 12.00.8804).
The combined build also used the Windows 2000 DDK (5.00.2195) and
Windows 98 Second Edition DDK.

- scripts/build-viewer.ps1 built RDCUVIEW.EXE. The PE was i386, Windows
  GUI subsystem 4.00, with 80 static imports exactly matching
  scripts/imports/rdcuview.imports. It imports AVICAP32, COMDLG32, GDI32,
  KERNEL32 and USER32. The link uses a custom entry point and no C
  runtime library. The import check self-test passed all 16 cases,
  including the missing and extra imports for -ExactExe.
- scripts/test-viewer.ps1 compiled and ran the JPEG helper test.
  All 43 checks passed. The cases cover insertion and the table bytes,
  existing partial DHT, a DHT between scans, entropy after DNL, invalid
  DNL length, truncation, missing markers, a short output buffer,
  marker fill bytes and FF00 stuffing. The script built and ran a copy
  with insertion disabled and caught five failed assertions.
- scripts/build-video.ps1 built x86/rdcuvdu.sys and x86/rdcuview.exe in
  the same folder. The driver's imports passed its list and both
  Windows 98 import floors. The viewer passed its PE and import checks.
  The build.ps1 self-test verified collection of rdcuview.exe and its
  class manifest row.
- On the build host, /list returned 0 and wrote one devices line naming
  Microsoft WDM Image Capture (Win32). /view returned 0 and reported
  13x7x24 for a BMP, a JPEG and the same JPEG with its DHT segments
  removed. A JPEG without its final EOI returned 1 and logged view=fail.
  /test accepted a .jpg output name, reported connect=fail and
  preview=fail for unavailable device index 9, and exited 1.
- The repository text, roadmap, kit fallback and build suite checks
  passed. The uvc98 arrival check matched the CamCheck arrival blob to
  the pinned source blob.

## Snapshot outcome readings

Build inputs are from commit 877253fb2e28c7cde129c793a8554a1bf6a1cfff.
MSVC 6.0 built the viewer alone and beside rdcuvdu.sys in the video
build. The viewer was i386, Windows GUI subsystem 4.00, with 80 exact
static imports and no C runtime. The driver passed both Windows 98
import floors.

All 58 host checks passed, including 15 snapshot cases. They check
the BMP outcome for grab and save failures, unreadable output, an
unavailable file size, readable current and stale BMPs, and conversion
from a written JPEG sidecar. They also check when a JPEG is required.
An altered copy with JPEG insertion disabled failed five checks,
and a separate copy that let JPEG decoding replace readable BMPs
failed three checks, including the two stale-BMP cases.

The text, roadmap, kit fallback and build suite checks passed. The
import self-test passed all 16 cases. The uvc98 arrival check matched
all 51 candidate files and the CamCheck blob, and its self-test
passed all 12 cases.

## JPEG rendering at 24 bits

Build inputs are from commit abe79f0f2336bd818836bdc898f358f37304638e.
These are single build-host readings.

On the 32-bit Windows build-host display, /view returned 0 and logged
13x7x24 for the generated BMP, JPEG and the JPEG with its DHT segments
removed. The REF.JPG fixture from the guest rig logged 32x24x24. An
indexed BMP logged 4x3x4, and a truncated JPEG returned 1 with view=fail.

A host harness called the viewer's rendering routine with a 4-bit
bitmap wrapped in IPicture. It read a 4x3x24 DIB and verified the red,
green and blue rows in order. The harness also called the decoded BMP
save path with the JPEG and its DHT-free copy. Both BMPs were 334 bytes,
matched byte for byte, and logged 13x7x24 on reopening. The indexed
source exercises rendering from a 4-bit bitmap. A low-colour display
and the Windows 98 SE and ME guests were not used for these readings.

MSVC 6.0 built the viewer alone and beside rdcuvdu.sys. The viewer was
i386, Windows GUI subsystem 4.00, with 79 exact static imports and no
C runtime. The driver passed both Windows 98 import floors. All 58
viewer host checks passed, and the altered copy with DHT insertion
disabled failed the five expected checks. The text, roadmap, kit and
suite checks passed. The import self-test passed all 16 cases. The
uvc98 arrival check matched all 51 candidate files and the CamCheck
source blob, and its self-test passed all 12 cases.

## JPEG rendering and BMP save regression tests

Build inputs are from commit 7b1d3a19bf859fdad1ceaee7bfd4d5c84facf599.
In single build-host readings, MSVC 6.0 built the viewer alone and beside
rdcuvdu.sys. The viewer was i386, Windows GUI subsystem 4.00, with 79
exact static imports and no C runtime. The driver passed both Windows
98 import floors.

The viewer suite passed 58 JPEG and snapshot checks and four Win32
render and save checks. The Win32 test verified the pixel rows of a
rendered 4-bit bitmap, accepted exactly 16 MiB of padded 24-bit pixels,
refused one row more, and compared the 24-bit BMP files saved from
JPEGs with and without DHT. Separately altered copies failed the
corresponding checks for inverted rows, an excessive image size,
lost BMP pixel data, disabled DHT insertion and a lost readable-BMP
preservation guard.

The built viewer reopened both saved BMPs at 13x7x24, opened the
32x24 JPEG fixture at 24 bits and kept 4 bits in the indexed BMP
fixture. It rejected a truncated JPEG. With a 3000x2000 JPEG it
reported the 16 MiB decoded image limit. With a file over 16 MiB it
reported the 16 MiB file size limit.

## QEMU guest readings

These are single emulator readings with the simulated UVC camera.
The [viewer rig](../../tests/guests/video/run_view.py) merged in
`654292ac`, with follow-up changes merged in `5bc88a85` and `3967c86d`.
The log names identify the runs.

The three runs below used QEMU EHCI. Windows 98 SE and ME ran
`rdcuehci.sys` with standard VGA at 16 colours. Both used RDCUVIEW.EXE
built at commit b539933565002c0c7fed9ad166b0947257610bdc with build inputs
from 2ac945a4aa3a67fc4b3589e7cff7bfd3abc965a9. Windows 2000 used its own
EHCI driver and standard VGA. Its log omits the display depth.

| System and log | RDCUVIEW.EXE SHA-256 | Picture viewing result | Camera preview and snapshot |
|---|---|---|---|
| Windows 98 SE, viewer-uvcsim-98se-r2.log | 6edd855f37534b28fdc4608e6c9c92110fbb7c7081147b8b5c4004fc730b7912 | JPEG 32x24x4, BMP 24x16x24 | rdcuvdu.sys started. Preview reached 30 frames. The RGB BMP snapshot reopened at 160x120x24. |
| Windows ME, viewer-uvcsim-me-r2.log | 6edd855f37534b28fdc4608e6c9c92110fbb7c7081147b8b5c4004fc730b7912 | JPEG 32x24x4, BMP 24x16x24 | rdcuvdu.sys started. Preview reached 30 frames. The RGB BMP snapshot reopened at 160x120x24. |
| Windows 2000, viewer-uvcsim-2000-r2.log | 97221834205e1027c490d7e9a4693256bb2cda924e7adf809967bb322c2b1790 | JPEG 32x24x24, BMP 24x16x24 | The camera node had no driver or service and rdcuvdu.sys did not start. Preview and snapshot were not read. |

On both 16-colour guests the rig flagged the JPEG result because it
expected 24 bits. Those snapshots were RGB captures, so the JPEG-to-BMP
fallback was not read. The Windows 2000 run used the 24-bit rendering
build from commit abe79f0f2336bd818836bdc898f358f37304638e.

### Windows 2000 SP4 with Windows USB drivers

In the single emulator reading `viewer-uvcsim-2000inbox-r3.log`, Windows
2000 SP4 ran on QEMU EHCI with its own `usbehci` and `usbhub`. The rig
used QEMU's Cirrus VGA (`cirrus-vga`) and set no guest colour depth.
The log does not record the display depth. The simulated EF/02/01 UVC
camera with one interface association appeared as one
`USB\VID_046D&PID_094C` devnode. SetupAPI listed the first interface's
compatible ids, including `usb\class_0e&subclass_01&prot_00`, and
selected `rdcuvdu.inf` on that match (log lines 164-199). The node
started `rdcuvdu.sys` with problem 0.

The earlier run (`viewer-uvcsim-2000-r2.log`) did not complete the
Found New Hardware install. Its SetupAPI excerpts show INF staging
without a camera install, and the camera stayed at problem 1 with no
service or driver (log lines 46-55). The inbox run went through the
Found New Hardware wizard (log line 30), and SetupAPI recorded a
successful camera install (log lines 162-219).

The inbox run used the 24-bit viewer build from commit
7b1d3a19bf859fdad1ceaee7bfd4d5c84facf599. The staged RDCUVIEW.EXE SHA-256
was `7c8e7f67936fc0639e6918a010d321d533e5e2ef6ccf93a4d827543bd6cc3a6a`.
The viewer connected through the Microsoft WDM Image Capture mapper,
read 30 frames and saved a 57,654-byte RGB BMP. It reopened the snapshot
at 160x120x24 and passed the BMP and JPEG viewing checks at 24 bits.
The rig exited 1 because it had no verified screenshot of the viewer
window during capture.
The current rig reports viewer-ui as NOTREAD.
The run covered video on the simulated camera.
The built-in microphone path remains unread. The physical Brio 100
reading on this stack is recorded below.

### Physical Brio 100 through QEMU

In the single Windows 2000 SP4 emulator reading
`viewer-brio-2000inbox-r3`, inbox EHCI started rdcuvdu and the viewer
connected and previewed at 640x480 RGB24 from YUY2. UVC PROBE/COMMIT
selected 640x480 YUY2 and video interface 1 selected alternate 11
(three 1,020-byte transactions per 125 us microframe). Count completed
isochronous IN records for endpoint 0x81 with status 0 in the USB
capture. All 23 completions were empty within a 1.806 ms burst, with
no later ISO records. The viewer reported a timeout with zero frames.
The capture does not establish why polling stopped.

The comparison reading `avs-brio-nt40-6` used NT 4.0, RDC EHCI and
AVStream on QEMU with the physical Brio 100. The trace pairs the
`usb_host_req_data` and `usb_host_req_complete` events for video
endpoint 0x81. Of 34,955 successful completions, 8,708 were empty.
The device had the same alternate and the usb-host settings were
`isobufs=16` and `isobsize=128`. The native AVStream test verified
changing 160x120 YUY2 frames. This reading used AVSTEST.

| Reading | Archived artifact | SHA-256 |
|---|---|---|
| Windows 2000 | `2000/usbhost-b2.pcap` | `862fe0f953b4171b1f1809610085b56f325bee74249829966c5fa306674d4768` |
| Windows 2000 | `2000/VIEW.TXT` | `319402ce1348fc5464290997de7b40e495476aeae8e6a7fb1d47fb45fb82d383` |
| NT 4.0 | `usb-trace.log` | `f4b2aed76b7ce9d66cf8eac91cb831e215aebccb9eb805a54a30d8a95709c56f` |
| NT 4.0 | `usb-host.json` | `c39e55e4a20fd52ea5bbda92e85f893c7e78f8bc9f8780dd33004a12ceb68acd` |
| NT 4.0 | `CAPTURE.TXT` | `49dc4b38f426af8b0915cad46b1ccfed4a3c7908a19d8f411367dea5e27151dd` |

### Known environment issue

Some boots of the Windows 98 SE base under QEMU with TCG spin after
the APM power-off request. These emulator readings count completed
viewer legs and separate control runs. All used the rig's `98se`
profile (`-machine pc -cpu pentium3 -m 256`, with ACPI on). Each listed
control run spun on the boot shown.

| Reading | Clean exits | Runs that spun |
|---|---|---|
| Viewer, large simulated camera configurations | 3 of 7 completed legs | `viewer-big8k-98se-k1-r2`, `viewer-big8k-98se-k1-rem1`, `viewer-big8k-98se-k1-rem2`, `viewer-ctl-big2453-98se-rem2` |
| No RDC drivers or EHCI | 4 of 6 runs | `viewer-g29-no-rdc-6` (b1), `viewer-g29-no-rdc-8` (b3) |
| RDC drivers, no camera | 5 of 6 runs | `viewer-g29-rdc-no-camera-5` (b2) |
| Matched uptime, no RDC drivers or EHCI, 300 s idle in b3 | 2 of 2 runs | None in these two runs |

The controls counted clean exits with a QMP `guest-shutdown` receipt
within 30 seconds of the request. The viewer legs predate that check.
The installer rig's `wng2b-98se-combined` showed the same class of hang
on the same Windows 98 SE base with plain `-machine pc`. See the
[issue record](../issues/windows-98-se-qemu-shutdown-spin.md) for the
profile evidence, QEMU build, firmware and sampled code.

[Record 0076, section 8](../design/0076-viewer-guest-checks.md#8-prompt-windows-9x-power-off)
requires a QMP `guest-shutdown` receipt and a natural QEMU exit with
code zero within 30 seconds of the power-off request for setup and
every poller boot on Windows 95, 98 SE and ME. A spin that misses the
deadline fails the rig's guest-exit check. Release 1 counts the 98 SE
and ME viewer readings on their functional checks under the
[maintainers' decision](../roadmap.md#windows-98-se-shutdown-spin-release-1-acceptance).

### Video worker join (record 0102)

**PASS.** Single QEMU EHCI emulator readings on Windows 98 SE and Me
captured from an emulated YUY2 UVC webcam. After streaming stopped,
QMP removed the camera and the test-only driver showed the 9x
exit-event-only join. See the [9x video join record](join-platform.md#video-worker-join-record-0102).

### Remaining readings

Task 8.6-R remains open. Read the 24-bit build at 16 colours on Windows
98 SE and ME, and complete the preview and snapshot readings with the
simulated camera and the real Brio 100. The Windows 2000 readings include
RDC EHCI and the Brio 100 on Windows' own stack. The task also covers
live status resuming after a picture closes or fails to open, and
reporting frame buffer allocation failure. Windows 95 and Windows 98
first edition are outside the viewer readings for this task.
