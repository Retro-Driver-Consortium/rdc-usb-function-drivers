# USB Video Class cameras

`rdcuvdu.sys`, "USB Video Class camera (RDC)" (name and wording approved by the maintainers): USB Video Class cameras as capture devices in kernel streaming programs, such as DirectShow and Video for Windows programs.

The driver is a minidriver of the stream class, `stream.sys`, for cameras of USB Video Class 1.0, 1.1 and 1.5.

## Systems

| System | What it gives the system |
|---|---|
| Windows 98 SE, ME, 2000 and XP before SP2, x86 | A camera's capture stream, with its formats and the processing unit's controls, to kernel streaming programs |
| Windows XP SP2 and later, and every 64-bit Windows | Nothing: Windows' own `usbvideo.sys` serves the camera |

Windows 98 first edition support is for release 2. One x86 image serves the first row; there is no 64-bit image. The installation file is `rdcuvdu.inf`, in setup class `MEDIA`, with `ks.inf` and `kscaptur.inf` included.

The staging of this driver is planned and not yet made: the installer is to stage it only on a system that has no `usbvideo.inf` of its own, so that a system where Windows has a USB Video Class driver keeps it. The driver's own ids are a better match for a camera than `usbvideo.inf`'s class alone, so offering it on such a system would take the camera from Windows' own driver; it is not to be offered there. The removal of the package from a system that gains `usbvideo.inf` later, by a service pack, is planned the same way and is not made either: until it is, rerunning the installer does not move a camera to Windows' own driver, and the package's ids keep the camera on this driver.

## What is served

1. The capture stream of a USB Video Class camera, one stream at a time for each camera.
2. Every YUY2, UYVY, NV12, I420, M420 and Y800 (grey) frame in its own format and as RGB24, and every MJPEG frame as MJPG; no other format is offered.
3. The frame sizes and frame intervals the camera describes.
4. The processing unit's controls, where the camera has them: brightness, contrast, hue, saturation, sharpness, gamma, white balance temperature, gain, white balance component and power line frequency, with the automatic modes of contrast, hue and both white balances.

The stream is offered to kernel streaming programs as a video capture pin, in the video and capture categories.

## Formats

The format table is built when the camera starts, in the order the camera lists its formats and frames. For every frame of a YUY2, UYVY, NV12, I420 or Y800 format the driver offers that format, and, where the table has no RGB24 entry of that size yet, an RGB24 entry just before it that it converts from the camera's frame: RGB24 needs no decoder, so every program can draw it. The first entry of the table is usually RGB24, but not always: a camera that lists MJPEG first, or Y800 first at a size it also offers in colour, has another format first. One RGB24 entry is offered for each frame size: it is made from the first colour format the camera lists at that size (YUY2, UYVY, NV12 or I420), and from Y800 only where no colour format has that size, so a program asking for RGB24 gets a colour picture where the camera sends one. For every MJPEG frame the driver offers an MJPG entry, which a program needs its own MJPEG decoder to use.

| Format | Bits for a pixel | Frame bytes |
|---|---|---|
| YUY2, UYVY | 16 | width times height times 2 |
| NV12, I420, M420 | 12 | width times height times 3 / 2 |
| Y800 (grey) | 8 | width times height |
| RGB24 (converted) | 24 | each row of width times 3 bytes rounded up to a multiple of 4, times height |
| MJPG | 24, the picture it decodes to | the camera's largest frame |

Whether a program can draw a format other than RGB24 depends on the system and on what else is installed. The setup files of Windows 98, ME and 2000 register no YUY2, UYVY or I420 decoder for Video for Windows; another device's driver or a program may add one. The setup files of Windows XP (its first release) register YUY2, UYVY and I420 decoders. None of these systems' setup files registers an NV12 or Y800 decoder. A program that cannot draw a format can take the RGB24 entry of the same size. The conversion to RGB24 uses the same arithmetic for every format (BT.601, studio range), so a camera's picture looks the same whichever format it sends.

Formats are chosen by their code: a camera's frame-based MJPEG is offered as MJPG, and a frame-based format of one of the codes above as that format. Other formats, such as H.264, are not offered: none of these systems' setup files registers a decoder for them. A camera that offers no format the driver takes is not started; a camera that offers MJPEG or an uncompressed format beside them is served with those.

A frame with a width or height of 0 is left out, as is one whose largest frame is not the frame bytes in the table above, and one whose width is odd (YUY2, UYVY, NV12, I420, M420) or whose height is odd (NV12, I420, M420). A frame whose source data is larger than 4 MiB is left out too; a 1920 by 1080 YUY2 frame, 4,147,200 bytes, fits. The table holds at most 128 entries; a camera that would need more loses the entries of its last frames.

Each entry gives the frame's shortest and longest interval, and its format the shortest. The interval a program asks for at the open is the interval the camera is asked for; the interval the camera commits to is the one delivered.

## Controls

The controls are the device properties of `PROPSETID_VIDCAP_VIDEOPROCAMP`:

| Property | Number | Control |
|---|---|---|
| `BRIGHTNESS` | 0 | brightness |
| `CONTRAST` | 1 | contrast |
| `HUE` | 2 | hue |
| `SATURATION` | 3 | saturation |
| `SHARPNESS` | 4 | sharpness |
| `GAMMA` | 5 | gamma |
| `WHITEBALANCE` | 7 | white balance temperature |
| `GAIN` | 9 | gain |
| `WHITEBALANCE_COMPONENT` | 12 | white balance as red and blue |
| `POWERLINE_FREQUENCY` | 13 | power line frequency: 0 off, 1 50 Hz, 2 60 Hz, 3 automatic |

Only a control the camera's processing unit names is in the table. The camera's value, step, range and default are read from it when it starts; white balance component has a range and a default for red and for blue, red first. Power line frequency's range is the camera's where it gives one, and otherwise the values its USB Video Class version has: 3, automatic, only from version 1.5.

Contrast (on a camera of version 1.5 or later), hue, white balance and white balance component also have an automatic mode where the camera has one: a set with the automatic flag turns it on, and a set with the manual flag, or with no flag, gives the value and turns the automatic mode off first. A get answers which mode is on. A mode the camera says it cannot set is not offered, and a control with neither mode is offered for reading only. After a reset of the camera its controls are set again, automatic modes first, and a control in automatic mode is left to the camera.

Color enable, backlight compensation and the digital multiplier have no control in the video core and are not offered. Properties 12 and 13 have the numbers later Windows kits give them; a program reaches them by number.

## Settings

None. The driver reads no registry value.

## Limits

- Windows NT 3.1 to 4.0 and Windows 95 are not served: they have no stream class, and the driver needs it.
- Windows XP SP2 and later, and every 64-bit Windows, are not served: Windows' own `usbvideo.sys` serves them.
- A camera whose hub presents its VideoControl interface and its streaming interface on two device objects is not served: the driver binds the interfaces of one device object, finds no streaming interface and does not start the camera.
- A camera's audio function is handled by a separate audio driver when the USB host stack exposes it as a separate function.
- A camera that is not USB Video Class, such as a vendor camera, is not served.
- The still pin and the camera's button are not served.
- MJPEG frames are passed through, not decoded; a program needs its own decoder.
- One capture stream at a time is served for each camera.
- On Windows 98 SE, unplugging a camera while the viewer previews can leave the viewer open and Windows unable to finish shutting down; close the viewer before you unplug the camera, and if Windows hangs, switch the computer off.

**Windows 2000 (draft).** On Windows 2000 SP4's own USB stack, a camera
whose first interface is VideoControl binds as one device and provides
video. Its built-in microphone has no separate driver. The RDC USB host
drivers (`rdcuehci.sys` and `rdcuxhci.sys`) follow the camera's interface
associations so separate drivers provide video and microphone audio.

## The installation file

`rdcuvdu.inf` binds the camera's video interfaces: `USB\Class_0E&SubClass_03&Prot_00` where a bus driver presents a camera's video function as a device of its own, and `USB\Class_0E&SubClass_01&Prot_00` and `USB\Class_0E&SubClass_01&Prot_01` for a camera's VideoControl interface. It does not bind `USB\Class_0E` alone, and it lists no camera's vendor and product id.

## Camera viewer (draft)

Run RDCUCAM.EXE in the release archive's `tools/` folder. It needs Video for
Windows and a camera driver that Video for Windows can open. The x86
viewer is built to subsystem 4.0 with no C runtime.

Select a camera and choose Preview to see its live picture. Stop releases
the camera, and Refresh lists the available devices again. Format and Source
open the driver's controls when it offers them. Snapshot saves a BMP
and also saves a JPEG beside it when the camera supplies MJPEG. View opens
BMP and JPEG files in a separate window and scales the picture to fit.
JPEG viewing and conversion to BMP depend on the OLE picture support
installed on the system. On a low-colour display OLE decodes at the
display depth. A 24-bit BMP saved from a JPEG keeps the colours OLE
kept. View and JPEG-to-BMP conversion accept up to 16 MiB for the JPEG
file and up to 16 MiB for the 24-bit pixel data, including row padding.

"RDC Camera Viewer" and the new interface wording are drafts awaiting the
maintainers' wording (record 0075).

See [README.md](README.md) for the other user documents.
