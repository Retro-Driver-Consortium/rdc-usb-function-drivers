# This project's HID minidriver

Readings of design record 0036 (record 0023, step 4; roadmap task 6.3): the HID core's USB half for a minidriver, `RdcuHidPassClass` in `src/basic/hid/rdcuhdco.c`, and the minidriver's WDM file `src/basic/hid/rdcuhdmw.c`, built into `rdcuhdu.sys`. Build-host readings; no emulator and no machine. The image is built and not read in a guest: its readings (record 0023, section 5, steps 4 and 5) are jobs of the shared guest queue, not run.

## What was run

- **This repository:** branch `wt/clsnext24`; the code at `a7d9196` (the HID core's files, the WDM file and `rdcuhdtm.c` as this record reads them; the later commits change `tests/host/rdcuhmwt.c`'s rule check and `scripts/test-hidmini.ps1`'s flags and three altered copies, and the image's sources not at all).
- **rdc-usb-core:** `ff006f817e1d980ae860318822c56687e2487492` (`scripts/core.commit`): its `src/include` read from a checkout of that commit, given as `-CoreDir`.
- **Where:** a second build host with the same kits (MSVC 6.0, the Windows 2000 DDK, the Windows 98 DDK's libraries, Open Watcom 2, the WDK 7.1), each script as its own run; and, while writing the code and for its altered copies, GCC for x86 (`-m32`, a WSL distribution's) on the build host.

## The HID suites

`scripts/test-hid.ps1 -Rebuild` at `a7d9196`, exit 0: each of its 12 suites built with no warning and passed with MSVC 6.0, MSVC 6.0 `-J`, Open Watcom 2 and Open Watcom 2 `-j` (48 builds). `rdcuhdtm`, new, 276 checks, 0 failures each way; the other suites' counts as before (`rdcuhdts` 83, `rdcuhdtw` 60, `rdcuhdtg` 237, `rdcuhdta` 133, `rdcuhdtq` 41, `rdcuhdtd` 89, `rdcuhdti` 1264, `rdcuhdtr` 358, `rdcuhdtl` 120, `rdcuhdth` 69, `rdcuhcst` 156). With GCC, the ten suites of the HID core that existed before were built from the branch and from its base `30de478` and their outputs compared: the same, byte for byte, each of the ten.

## The minidriver's suites

`scripts/test-hidmini.ps1` at `51bba63`, exit 0:

| Leg | `rdcuhmwt` | `rdcuhdtm` |
|---|---|---|
| MSVC 6.0, `rdcuhmwt` at `/W4 /WX /Za`, `rdcuhdtm` at `/W3 /WX`, `/Od` | 191 checks, 0 failures | 276 checks, 0 failures |
| The same, `/O2` | 191 checks, 0 failures | 276 checks, 0 failures |
| Open Watcom 2, `wcl386 -w3 -we -ox` | 191 checks, 0 failures | 276 checks, 0 failures |
| WDK 7.1, amd64, `/O2` | 191 checks, 0 failures | 276 checks, 0 failures |
| Altered copies (20 of `rdcuhdmw.c`, 15 of `rdcuhdco.c`), MSVC 6.0 `/Od` | 35 of 35 caught | |

At `ec1f41f` three of the altered copies of `rdcuhdmw.c` did not build at `/W4 /WX` (a function left unused, a constant condition, a variable left unread) and were counted as failures of the run, 32 of 35 caught; they were rewritten at `51bba63` to build, each still a break.

GCC (`-m32 -std=c89 -Wall -Wextra`, with its address and undefined-behaviour checks, no warning): `rdcuhdtm` 276 checks, 0 failures, its one leak the instance the kept-transfer case leaves on purpose (the layer below keeps it, `rdcuclle.h`); `rdcuhmwt` 191 checks, 0 failures, no report of either check. The 35 altered copies of the script, built by GCC and run: 35 of 35 caught, each by a failed check.

What the checks read:

- **`tests/host/rdcuhdtm.c`** (the core's USB half for a minidriver, on a fake lower edge and host of its own): the class table; the attach's requests in order (`GET_DESCRIPTOR` of the report descriptor to the interface with the HID descriptor's length, `SET_PROTOCOL` report to a boot interface alone, `SET_IDLE` 0), its kept descriptors and ids, the pipe at the buffer's size; eleven refusals (no HID descriptor, one naming no report descriptor or no class descriptor, a length of 0 or past the control limit and one at it read, a short read, a refused read, no interrupt IN endpoint, an endpoint of 2 to 6 bytes ending the configuration, a pipe not opened, no memory at each of four allocations), each leaving nothing; the reads (none before a read, one at a time, a second refused busy, the read ended before its report, one asked inside the report's call, a transfer of no bytes, a failed one, a stall and its pipe reset); the split (two reports one a read, a report cut off dropped, an ID of no input report ending the walk, a short first report, two reports each read asked inside the last, a descriptor with no input report given whole, no transfer armed while a report is left, Work included); the requests (run by Work alone, in order, `SET_REPORT` and `GET_REPORT` with type and ID, the bytes read, a stall given back, four refusals at the call, the queued ones done cancelled at the detach and one asked then refused); a reset's begin between the completion's look and its taking of the reports, its restore and end; a kept transfer; no event, no timer, no setting, no call out with the lock held.
- **`tests/host/rdcuhmwt.c`** (the WDM file over `tests/host/hmwdm`, with a WDM host and a USB half of the test's): the registration and the entries; requests before a start; the start (the bus's failure, pending or not, no host, a host not started deleted, the order down first, the device below and the class table's match); the descriptors and the attributes with their rooms; the reads (held, completed, cut at the room, two held and the next asked from the report's call, cancelled, one whose cancel had begun passed over, cancelled before held, a report left given inside the call, busy); the requests (the packet's ID, buffer and length, the bytes read, each status mapped, a refusal, a short packet, no memory); the rundown of a stop, a surprise removal and a removal (the host stopped and deleted before the request goes down, the reads ended, the queued request cancelled, a descriptor's copy and a cancel under way each waited for, a start again); power and the queries; no spin lock held over a call into the core or a completion; every allocation given back.

## The images

- `scripts/build-hidmini.ps1` at `a7d9196`, exit 0: `x86\rdcuhdu.sys`, 46,944 bytes, SHA-256 `c63198ed5aed16d620cb799efa7dbcd6c6b2e825692e72f8d7cb610e0824d1c2`; its PE headers (x86, subsystem 4.00, native); its 33 imports (29 of `ntoskrnl.exe`, `ZwWaitForSingleObject` among them, three of `hal.dll`, `HidRegisterMinidriver` of `hidclass.sys`) the rows of `scripts/imports/rdcuhdu.imports`, within both Windows 98 lists (`scripts/check-imports.ps1`), the kernel and HAL ones declared by the Windows 98 DDK's libraries and in `winwdm-surface.exports` or named beyond it, the one of `hidclass.sys` the stand-in's export.
- `scripts/build-hidclass.ps1` at `a7d9196`, exit 0: `x86\hidclass.sys`, 49,888 bytes (the HID core's new form linked in, not called there), its export and imports checked as before.
- `scripts/test-hcwdm.ps1` at `a7d9196`, exit 0: 201 checks, 0 failures each of five legs, 36 of 36 altered copies caught, as before.

Logs: the second build host's run logs, kept with the lane's scratch.
