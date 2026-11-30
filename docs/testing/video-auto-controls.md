# The camera's automatic modes and power line frequency, on the build host

Readings of design record 0044, section 18 (roadmap task 8.4): the processing unit's automatic controls, white balance component and power line frequency in the video core (`src/class/video/rdcuvdco.c`, `rdcuvdio.h`), the controls map (`rdcuvdpc.c`) and the WDM file of `rdcuvdu.sys` (`rdcuvdsm.c`). Host tests and the image's build only: no controller, no system, no camera. Not read in a guest; that reading is task 8.4-R.

## What was run

- **This repository:** branch `wt/camauto`, the commit that adds this record, on the class batch's tree `3af9b505` with the image hold of `rdcuvdu.sys` taken in (its three commits, which the class batch merges on their own branch).
- **rdc-usb-core:** `src/include`, `src/common` and `tests/host` of the commit `scripts/core.commit` names, `e83c301f`, read in place.
- **Compilers:** MSVC 6.0 (`cl -W3`) and Open Watcom 2, x86, by the scripts below; and gcc 32-bit in WSL, the three tests run at this commit with the same counts and 0 failures.
- **The source the checks are taken from:** the UVC 1.5 and 1.1 specifications and WDK 7.1's `ksmedia.h`, as record 0044, section 18.1, names them.

| Script | Test | Checks | Failures | Build warnings | Altered copies caught |
|---|---|---|---|---|---|
| `scripts/test-video.ps1` | `tests/host/rdcuvdtc.c` (the core) | 578 | 0 | 0 | 76 of 76, MSVC 6.0 and Open Watcom 2 |
| `scripts/test-videopc.ps1` | `tests/host/rdcuvdtp.c` (the map) | 149 | 0 | 0 | 42 of 42, both |
| `scripts/test-videosm.ps1` | `tests/host/rdcuvdtw.c` (the WDM file) | 457 | 0 | 0 | 55 of 55, both |

`scripts/test-videosm.ps1`'s kit compile: `rdcuvdsm.c` compiled against the Windows 2000 DDK's headers with no warning, its 56 external symbols each the image's, both Windows 98 lists' or `STREAM.LIB`'s. `scripts/build-video.ps1`: `rdcuvdu.sys`, x86, 47,008 bytes, SHA-256 `445b9290c93185b7bf5460676f6dfdd731ef16686cd18817a797dfc92f3a54cb`, built, and the import check "1 binaries within their lists and both Windows 98 floors". `python scripts/arrival-video/video_arrival.py check` against WINUSB 1.4-pre: 149 edits, the three destinations equal to the map's text, 0 failures. Single readings; the tests are deterministic.

## What the checks hold

- **The core:** the processing unit's bits 7, 11, 12 and 13 as selectors `0x0C`, `0x10`, `0x0B` and `0x0D`, and bit 18 as `0x13` from a camera of UVC 1.5 and not from one of 1.1; an automatic control read by GET_CUR, GET_DEF and GET_INFO alone, one byte each, its range 0 to 1; power line frequency read in one byte, its range the camera's, else 0 to 3 for 1.5 and 0 to 2 for 1.1, and a reversed range or a maximum of 3 from a 1.1 camera not taken; white balance component in four bytes, blue low and red high; GET_INFO in `Info` with its read bit, a refused or short one leaving the call done; a manual control's refused GET_MIN still refusing the call; a manual set with its automatic control on, the automatic control read, set to 0 and then the value sent, and with it off only read; a refused turn-off refusing the set; after a device reset, the automatic controls set before the others, manual mode set again where no set of the automatic control had been needed, a control left to its automatic control, SET_CUR alone, and a refused restore of an automatic control failing the restore.
- **The map:** the ten properties in record 0044, section 18.2's order; power line frequency offered; an automatic control alone, with no manual one, not offered, and not read when its manual control's read fails; the automatic controls read and kept only when named and read; the capabilities from GET_INFO's D1, a GET_INFO not read taken as settable; a get's flags from the automatic control, and a refused read of it refusing the get; AUTO sending 1 to the automatic control and no value, MANUAL and 0 the value; a mode the item lacks, both flags and an unknown flag refused with no call; white balance component's red and blue ranges, a get answering red then blue, a set sending blue low and red high, a component outside 0 to 65535 refused; power line frequency's values passed as they are, with no AUTO flag.
- **The WDM file:** six properties of the test's camera, among them 12 and 13; each item's data size, S2's for white balance component; no set in the item of a control with no mode, and a set of it refused at once without a call of the map; white balance component's two stepped ranges and two defaults, red's first; its get answering `Value1` red and `Value2` blue at S2's size, a request at S's size too small, its set passing both values; contrast's flags and capabilities as the map answers them, and an automatic set passed to the map.

## Not read

A camera or a simulated one; the stream class's answer to a property's basic support from these tables; a program on Windows 98, ME or 2000 asking properties 12 and 13. These are task 8.4-R's reading.
