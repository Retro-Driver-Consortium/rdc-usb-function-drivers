# The HID class stand-in's WDM file and its image

Readings of design record 0023, step 3 (its section 10; roadmap task 6.3) and record 0032, step 2 (its section 11; task 6.4, its NT half): `HIDCLASS.SYS`, built from the WDM file `src/basic/standin/hidclass/rdcuhcwd.c` and the files beside it, and the WDM file's part with no system header, `rdcuhcwm.c`. Build-host readings; no emulator and no machine. The image is built and not read in a guest: its readings are listed to be run (record 0023, section 5, step 3), none was run.

## What was run

- **This repository:** branch `wt/clsnext19` at `4f21bcc`: the files of `src/basic/standin/hidclass`, `tests/host/rdcuhcwt.c`, `tests/host/rdcuhcwl.c`, `scripts/test-hcwdm.ps1`, `scripts/build-hidclass.ps1`, `scripts/imports/hidclass.imports` and `scripts/imports/winwdm-surface.exports` as this record reads them.
- **rdc-usb-core:** `ff006f817e1d980ae860318822c56687e2487492` (`scripts/core.commit`): its `src/include` read from a checkout of that commit, given as `-CoreDir`.
- **Where:** a second build host with the same kits (MSVC 6.0, the Windows 2000 DDK, the Windows 98 Second Edition DDK's libraries, Open Watcom 2, the WDK 7.1), each script as its own run; and, while writing the part and for its altered copies, GCC for x86 (`-m32`, a WSL distribution's) on the build host.

## The part with no system header

`scripts/test-hcwdm.ps1`, exit 0:

| Leg | Result |
|---|---|
| MSVC 6.0, C, `/W4 /WX /Za /Od` | 201 checks, 0 failures |
| MSVC 6.0, C, `/W4 /WX /Za /O2` | 201 checks, 0 failures |
| MSVC 6.0, C++, `/W4 /WX /TP /O2` | 201 checks, 0 failures |
| Open Watcom 2, `wcl386 -w3 -we` | 201 checks, 0 failures |
| WDK 7.1, amd64, `/W4 /WX /O2` | 201 checks, 0 failures |
| Layout check `rdcuhcwl.c`, WDK 7.1 kernel headers, x86 and amd64 | compiled, exit 0 each |
| Altered copies of `rdcuhcwm.c` | 36 of 36 caught |
| Altered copies of `rdcuhcwm.h` | 2 of 2 refused by the layout check |

GCC (`-m32 -std=c89 -pedantic -Wall -Wextra -Werror`, with its address and undefined-behaviour checks): 201 checks, 0 failures, no report of either check; the 36 altered copies, built by GCC and run, each caught (36 of 36).

What the checks read (`tests/host/rdcuhcwt.c`):

- **The requests' forms:** each of the seven requests of the stand-in's part as the minidriver's: its control code by value (`0x000B0003`, `0x000B0027`, `0x000B0007`, `0x000B000B`, `0x000B000F`, `0x000B0192`, `0x000B0191`), its input and output lengths, its buffer; the descriptors, the attributes and a read with the buffer itself and its room as the output length, no packet written; a written report, a feature report got and set through a `HID_XFER_PACKET` of the request's buffer, length and ID, its size the input length (written, set) or the output length (got); a feature report of ID 0; a request 0 and 99 refused, nothing written.
- **Plug and Play:** a start, also after a stop; a stop and a surprise removal stopping the part, and passed to the minidriver alone where the part is stopped; a removal, also after a surprise removal; twelve other minor codes passed.
- **The work entry's runs:** a wake queued once, a second while queued nothing; a run; a wake during a run not queued beside it, one run more after it and no third; a timed wake armed, a later one leaving it, one due at the same time leaving it, an earlier one re-armed and due at the earlier time; fired, queued; fired while queued nothing; fired while running, queued after the run; the clock's wrap both ways; the flush: no wake taken, no run of a queued item, idle only once the armed timer is cancelled or has fired, a run in progress ending with no more.
- **The report half's timer:** armed, a later ask leaving it, an earlier one re-armed, its run clearing it; asked during its run and not armed beside it, the earliest of three asks during a run kept and armed when the run ends for the time left, at once where that time has passed, nothing armed after a run with nothing asked in it; a flush during a run, the ask made in it dropped, idle once the run ends; nothing after the flush.
- **The registry:** a `REG_DWORD` and four bytes of `REG_BINARY` read little-endian; two and three bytes, another type and no data not numbers, nothing written; a setting within its bounds, at each bound, below, above and not read; the NT version of "3.1", "3.10", "3.5", "3.51", "4.0" with and without its terminating zero, and eight texts that are not one.
- **The lights:** the HID core's `ULED_SCROLL`, `ULED_NUM` and `ULED_CAPS` the same bits as the NT keyboard indicators'.

The layout check (`tests/host/rdcuhcwl.c`) holds to the WDK 7.1's `ntddk.h` and `hidport.h`: the seven control codes, `HID_REVISION`, the sizes and offsets of `HID_MINIDRIVER_REGISTRATION`, `HID_DEVICE_EXTENSION` and `HID_XFER_PACKET`, eight `IRP_MN_` values, `REG_BINARY` and `REG_DWORD`, and the eleven status values of `rdcuhcsp.h`. Its two altered headers: the set-feature code's method, and the packet's first two fields swapped.

## Altered copies

Each copy of `rdcuhcwm.c` breaks one rule; each is counted caught only when its run ends with its summary line and a failed check (a fault is not a catch).

| What it breaks |
|---|
| a written report given as the buffer itself, no packet |
| a got feature report's packet size given as the input length |
| the packet's report ID lost |
| the packet's length one long |
| a read sent with the HID descriptor's code |
| the got feature report sent with the set's code |
| an unknown request formed |
| the output length 0 |
| a surprise removal passed alone |
| a stop of a stopped device stopping the part again |
| a later timed wake replacing an earlier |
| an armed timer set again without a cancel |
| the due times compared without the wrap |
| a wake during a run lost |
| a run's end not bringing the wake asked during it |
| a fired timer queuing the item twice |
| a fired timer queuing the item beside a run |
| a wake taken after the flush |
| a queued item run after the flush |
| a fired timer queuing after the flush |
| the report half's timer counted armed while it runs |
| the report half's timer armed after the flush |
| the report half's timer armed while its call runs |
| a later ask during a run replacing an earlier |
| a run asked during a call not armed when it ends |
| the time left not held at 0 once past |
| idle while a run is in progress |
| a cancelled timer counted armed |
| a number taken from two bytes |
| a number read big-endian |
| four bytes of `REG_BINARY` refused |
| a setting above its most taken |
| a setting not read taken |
| "3.1" read as 3.01 |
| a counted terminating zero refusing the version |
| a version with text after it taken |

## The image

`scripts/build-hidclass.ps1`, exit 0: `x86\hidclass.sys`, 47,520 bytes, SHA-256 `4b2a75efad78d882a0a118fddf46eb2066fcd6f28d304a19cffcd3dac51d1e7e`; machine x86, subsystem version 4.00, native; its exports exactly `HidRegisterMinidriver`; its 40 imports, five of `hal.dll` (`KeStallExecutionProcessor`, `KfAcquireSpinLock`, `KfLowerIrql`, `KfRaiseIrql`, `KfReleaseSpinLock`) and 35 of `ntoskrnl.exe` (`scripts/imports/hidclass.imports`), each declared by the Windows 98 Second Edition DDK's `LIB_I386_FREE_WDM.LIB` or `LIB_I386_FREE_HAL.LIB`, each among the 315 names of `scripts/imports/winwdm-surface.exports`, and the image within its list and both Windows 98 lists (`scripts/check-imports.ps1`: "1 binaries within their lists and both Windows 98 floors").

## The suites beside it

On the same second build host and commit: `scripts/test-ntport.ps1` exit 0 (266 checks, 0 failures, each of its five legs; 48 of 48 altered copies caught; its layout check for x86 and amd64 and 2 of 2 altered headers refused); `scripts/test-hid.ps1 -Rebuild` exit 0 (44 builds, each with no warning and exit 0; `rdcuhcst` 156 checks, 0 failures, each of its four ways). No file either reads changed in this step.

## What this does not read

- The WDM file itself: it has no host test; what it decides with no system header is `rdcuhcwm.c`'s, read above, and the rest is the system's side of the part (record 0023, section 10).
- Any guest: the image is loaded by no system here. The readings of record 0023, section 5, step 3 (NT 4.0 and NT 3.51 under `WDMHOST.SYS`, a minidriver loading on the stand-in) and the load on Windows 95 under `WINWDM.386` are listed to be run, with the rig they need.
- How Windows' own `hidclass.sys` fills a `HID_XFER_PACKET` and the lengths it gives with one (record 0023, section 10); whether the Software hive can be read when the host starts (record 0032, question 637).
