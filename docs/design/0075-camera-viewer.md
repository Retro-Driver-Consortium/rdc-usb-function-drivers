# 0075 - Camera viewer from CamCheck

The viewer was renamed to `rdcucam.exe` in release 1 (maintainers).

Status: Proposed. The adaptation proceeds on the maintainers' decision
(maintainers: "Viewer from CamCheck"). The maintainers asked to keep this
record Proposed until they take it, even though an independent review
agreed with the design.

Release 1 carries the viewer in the video set. Question 3 put CamCheck
outside as a test helper. The later decision brings in its camcheck.c
whole from usb-wdm-free 0.1.12, commit 8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b,
as src/class/video/rdcuview.c. It arrives directly in src/ because it
is one file from the maintainers' own project. Its arrival commit
a6a1fef5bdcd65d8f525108f90b3212a48ae3723 holds the source blob
57bf39e9840c40412ffb2d39a3dc1c8e3ad36c11 with its notices. The uvc98
arrival check compares that commit's blob with the pinned source.

## Viewer

RDCUCAM.EXE uses the RdcuCam window class. "RDC Camera Viewer" and the
new user-visible wording are drafts awaiting the maintainers' wording.
The utility keeps CamCheck's VfW device selection, Refresh, Preview, Stop
and Format and Source dialogs. It fits the work area at 640x480 and
ignores AVICap's error ID 0 clear notification.

Snapshot grabs a still without stopping preview and saves a BMP with
AVICap. The callback buffer is sized from the camera format and capped
at 8 MiB. It is resized when a format or source dialog can change the
format. It can also save a JPEG sidecar from the most recent bounded
callback buffer for MJPEG, or when a compressed format fails to save a
BMP and the buffered frame contains JPEG. The sidecar path is checked
when a snapshot needs it. The JPEG fallback preserves any BMP the
viewer can read at the chosen path. If the grab or AVICap save fails
and a readable BMP is already there, the viewer preserves that file and
reports the BMP snapshot as failed even if it writes the JPEG sidecar.
It can decode the sidecar into a 24-bit BMP when the file there is
missing or unreadable. A saved BMP that cannot be read is reported
separately from a failed save. The live status and test log report frame
buffer allocation failure.

View opens BMP or JPEG in a separate window and scales it to fit. Live
status updates resume when the picture window closes or opening a
picture fails. The JPEG path dynamically loads OLE picture support and
inserts the ITU-T T.81 Annex K.3 defaults (Tables K.3 to K.6, segment
layout in B.2.4.2) only if the frame contains no DHT segment. A frame with
any existing DHT segment is passed through unchanged, even when it
defines only some table IDs. The marker check tolerates entropy
continuing after DNL.

On a low-colour display OLE decodes at the display depth. In the single
emulator readings on Windows 98 SE and ME with 16-colour VGA, the earlier
viewer logged 4 bits for the JPEG. The 24-bit viewer logged 24 bits on
Windows 2000. See [the viewer readings](../testing/viewer.md#qemu-guest-readings).

The viewer takes the pixel size from OLE's bitmap and renders through
IPicture into a 24-bit DIB section. It releases IPicture after rendering.
Display, view logging and the BMP fallback use that DIB. A 24-bit BMP
saved from a JPEG keeps the colours OLE kept when decoding it. View
and JPEG-to-BMP conversion limit both the JPEG file and the rendered
24-bit pixel data to 16 MiB each, counting row padding in the pixel
data. BMP inputs keep their own bit count.

Recording, a codec and system files stay out.
[ITU-T T.81](https://www.w3.org/Graphics/JPEG/itu-t81.pdf#page=162)

## Build and package

MSVC 6.0 builds an ANSI x86 GUI executable at subsystem 4.0 with no
C runtime. Static imports are checked against a dedicated list.
The build of the video set places the viewer beside rdcuvdu.sys in x86.
scripts/build.ps1 also builds the viewer on its own and collects it in
the class set. The function-driver release package carries the standalone viewer at `tools/rdcucam.exe`.

## Readings

A host test checks JPEG segment scanning and insertion, including input
that already defines tables and truncated input. It also checks the
snapshot outcome from the grab, BMP save and read, and JPEG sidecar
results. A Win32 host test checks indexed bitmap rendering through
IPicture, row order, the 16 MiB limit and the decoded BMP fallback.
Task 8.6-R should cover live status resuming after a picture closes or
fails to open (holdStatus) and reporting a frame buffer allocation
failure.
The build checks the image header and exact imports. The viewer writes
ASCII key=value logs
for these guest commands.

    RDCUCAM.EXE /list <log.txt>
    RDCUCAM.EXE /view <file> <log.txt>
    RDCUCAM.EXE /test <device-index> <frames> <out.bmp> <log.txt>

The commands also accept a leading hyphen. List writes the available
driver descriptions. View loads a file and reports its dimensions and
bit count. Test waits up to 60 seconds after preview starts for the
requested callback count, takes a snapshot and loads the saved BMP.
The exit code is 0 for success and 1 for failure.

Task 8.6-R plans preview and snapshot readings with rdcuvdu.sys and both
a simulated UVC camera and the real Brio 100 on Windows 98 SE, ME, 2000
and XP, including 16-colour displays on Windows 98 SE and ME. Windows 95
and Windows 98 first edition are outside the viewer readings for this task.
