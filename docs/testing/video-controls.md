# The video controls map, on the build host

Readings of design record 0044, section 6 (roadmap task 8.2, step 3): the processing unit controls' map `src/class/video/rdcuvdpc.c` and its host test. Host test only: no controller, no system, no camera.

## State

**Compiled and run.** `scripts/test-videopc.ps1` with MSVC 6.0 and Open Watcom 2: 91 checks, 0 failures, 0 build warnings and 26 of 26 altered copies caught with each (the map is written against the contract core's instance, as question 919 asks; an earlier form of it, on the seam core's call `UvcControl` and a camera's id, ran 92 checks and the same 26 copies, a reading of that form and not of this file). The test is also built under the build host's gcc in WSL when iterating (`gcc -m32 -std=c89 -pedantic -Wall -Wextra -Werror`). Open Watcom once warned W201, unreachable code, at the check of the kit's flag numbers, a condition known at compile time; the check reads them through variables. Nothing here is a guest reading.

## What was written

- **This repository:** the commit that adds this record.
- **The source:** the map written here, with the property numbers, flags and range form taken as facts from the Windows 98 DDK's `inc\win98\KSMEDIA.H` (3324-3349) and `inc\win98\KS.H` (188-192, 228-232), GAIN's number from the XP DDK's `inc\wxp\ksmedia.h` (3680) and WDK 7.1's `inc\api\ksmedia.h` (4553), and the selectors from `src/class/video/rdcuvdio.h` (`WINUSB_VCTL_*`); no system header and no kit header is included.
- **The core:** read in place, its `RdcuVdControl` on the instance a map is given the one call the map makes (`src/class/video/rdcuvdco.h`; `ControlNow` in `rdcuvdco.c`, for GET_CUR, GET_MIN, GET_MAX, GET_DEF and GET_RES in one call, which answers done only when every GET answered its whole value, a refused or short GET answered by the core's status).
- **The test:** `tests/host/rdcuvdtp.c` with `src/class/video/rdcuvdpc.c`, by `scripts/test-videopc.ps1`, with MSVC 6.0 and Open Watcom 2, x86. The core is the test's fake `RdcuVdControl`, answering two cameras that the test sets up, each the instance a map is given; the class repository's `src\include` and `rdc-usb-core`'s are read in place for nothing but the types and the core's declarations.
- **The altered copies:** 26, each of `rdcuvdpc.c` with one rule broken, built and run, and caught when the test fails.

## What the test holds the map to

- **The table:** the eight properties with their processing unit selectors, in record 0044, section 6's order: brightness, contrast, hue, saturation, sharpness, gamma, white balance and gain. A property the camera has not is not offered, and neither is one the core has no selector for (color enable, backlight compensation) nor power line frequency, which the core serves.
- **The start's reads:** only the controls the camera's processing unit names are read, one call each, on the camera's instance and with SET_CUR clear; each item's step, range and default are the core's GET_RES, GET_MIN, GET_MAX and GET_DEF.
- **A refused read:** a control the camera names but whose read fails is left out, its property is not offered, and a get or a set of it is refused with no call. The core's `ControlNow` answers a refused GET by its status and a short GET by `RDCUCL_E_IO` (fixed beside this record, with its cases in `tests/host/rdcuvdtc.c`), so the map's reading of done as every read succeeded holds.
- **A get:** the camera's current value through the core's call, with the flags and capabilities manual; a refused get returns the core's status and leaves the caller's answer as it was.
- **A set:** the value sent through the core's call; 0 and MANUAL are taken, AUTO alone, AUTO with MANUAL and an unknown flag are refused with no call, and a set the core refuses returns its status.
- **Two cameras:** two maps of two cameras keep their own instances and ranges; a map reused for a shorter list keeps only the new controls.
- **The core's values:** a signed range, a negative default and the unsigned white balance reading (0 to 65535) are kept as the core gives them; the map masks nothing.

## Signed and unsigned

The core reads every two-byte control as signed but white balance temperature and gain, which it masks to 0..65535 (`ControlNow` in `rdcuvdco.c`). Which processing unit controls the UVC specification makes unsigned was not read here, the specification not being among the sources read. The map keeps what the core gives, in a `LONG`; a decision, and any change of the core, is **task 8.3's question** (record 0044, section 13, "Signed control values"). Until then the WDM file's basic support carries the map's values as they are.

## Open

- The map's numbers are written as the kits have them; holding each equal to the kit's enum by a compile-time check belongs to the WDM file `rdcuvdsm.c` (record 0044, section 9, step 4), which includes `ksmedia.h` and `ks.h`.
- That the stream class answers a property's basic support from the device's tables is record 0044, section 6's inferred point and remains a guest reading.
