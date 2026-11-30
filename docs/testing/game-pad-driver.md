# The game pad driver, on the build host

Readings of design record 0018: usb-wdm-free's `xpad98` arrived as `rdcupad.sys`, its arrival's checks, its host tests, its build and its imports. The guest readings are `game-pad-driver-guests.md`'s.

## What was run

- **This repository:** branch `wt/pads`, the commit that adds this record.
- **The source:** usb-wdm-free, commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b`, read with git in a clone.
- **Compilers and kits:** MSVC 6.0 (`cl` 12.00.8804), the Windows 2000 DDK, the Windows 98 SE DDK's import libraries, WDK 7.1 (7600.16385.1), Open Watcom 2, Python 3.

## The arrival

`python scripts/arrival-pads/pads_arrival.py check`: the candidate, 25 files, 6,646 lines, 12 lines rewritten as listed, 0 differences; the range map, 25 files, 25 ranges, 31 renames, 46 edits, 0 failures; 19 destinations, each 0 differences. `self-test`: 0 failures.

## The host tests

`scripts/test-pads.ps1 -RequireSim`, exit 0:

- `rdcupdts`: 5,298 checks, 0 failures, with MSVC 6.0 (`/W4 /WX`, `/Od` and `/O2`) and with Open Watcom 2 (`-wx -we`), no warning.
- The INF check: `rdcupad9` 138+3+81 ids, `rdcupad2` 138+81, `rdcupadx` 81 twice; none of the 25 ids left out.
- The simulator: 15 tests, OK.
- Altered copies: 14 of 14 of the sources and 3 of 3 of the INFs caught, each by a named check. Two others, tried first, were not caught (another vendor's start packet sent for a product id no test shares; one of the 25 ids changed in the table) and are in `docs/issues/game-pad-known-issues.md`; a third was a bad copy that returned no value, and was replaced.

Then, with record 0018's changes C1 to C3: `rdcupdwt`, 89 checks, 0 failures, with MSVC 6.0 (`/W3 /WX`, `/Od` and `/O2`) and Open Watcom 2 (`-w2 -we`), no warning; the others as above; altered copies 25 of 25 and 3 of 3 (a twelfth of the front end, D0 resuming a deactivated device, changed nothing that the cancel after sending does not undo, and was left out).

Then, on branch `wt/padsrd` with the answer to question 337 and the simulator's kept status answers (record 0018, section 8): `pads_arrival.py check`, 25 ranges, 31 renames, 80 edits, 0 failures, each destination 0 differences; `scripts/test-pads.ps1`, exit 0: `rdcupdts` 5,298 checks and `rdcupdwt` 104, 0 failures, with each compiler and flag set above; the INF check `rdcupad9` 157+3+81 ids, `rdcupad2` the same, `rdcupadx` 81 twice, `x360c`'s 25 as `rdcupddt.c` has them, 19 claimed, the 6 with no row in no INF; the simulator 16 tests, OK; altered copies 26 of 26 of the sources and 5 of 5 of the INFs caught.

Single readings on the build host; the tests are deterministic, with no timing and no device.

## The build

`scripts/build-pads.ps1 -Tools`, exit 0, and `-Trace`, exit 0. Every file compiled with `/W3 /WX` by both compilers.

| File | Bytes | SHA-256 |
|---|---|---|
| `x86/rdcupad.sys` | 25,728 | `eef6c946d9366c6837a32c999dbe4dc9e56ef5200dfd63a8937678ed0f5424f8` |
| `x86/rdcupad9.inf` | 10,405 | `c63321ebfa9dc73157872615d62987feef4aa3ab24d0768d6f086ebf0c264f11` |
| `x86/rdcupad2.inf` | 10,112 | `3a0699aef7459b709b08bc0b592985841a4e417f19d1fe2dad51cc0ed0857932` |
| `x86/rdcupadx.inf` | 7,856 | `e4bf662e8babbe8aff59ea9ee4b87c69c85e8dba4cc7909b52fa01131e24a351` |
| `amd64/rdcupad.sys` | 33,792 | `8d8de971aba60e8d9c664e93cbe5236e7fd5e2fbd9f14be3bf040760f6528012` |
| `tools/JOYTEST.EXE` | 16,384 | `df10c035cd7456a59831bb73b3490d6cdcae9d87f94f7f78913a829eafa22753` |
| `tools/HIDTEST.EXE` | 16,384 | `e38b28617bafa4dda4d78f146c66d4a128fe37bc958c1511adbfa8cda6b98006` |
| `trace/rdcupad.sys` (for readings only) | 26,688 | `66c54a8169e55e95ee14684fd34396e9fdb4547edbdedd907f4660b0a80d0378` |

The linker stamps the time of the link into an image, so another build has another hash. Headers: x86, native, subsystem 4.00; amd64, native, 5.02.

## The imports

x86: 27 (24 of `ntoskrnl.exe`, 2 of `hal.dll`, `HidRegisterMinidriver` of `hidclass.sys`); amd64: 23 (22 of `ntoskrnl.exe`, and the same one). `scripts/check-imports.ps1`: the x86 image within its list and both Windows 98 lists, the amd64 one within its list; every x86 import declared by the Windows 98 DDK's import libraries. Its self-test: 12 cases, 0 failures.

Read once against each system's files, by name:

| System | Files read | Missing |
|---|---|---|
| Windows 98 first edition | `ntoskrnl.exe` and `hal.dll`, the "98 FE" column of rdc-usb-windows's `docs/gap-analysis/wdm9x.csv`; `hidclass.sys` 4.10.0.1998 (19,616 bytes, SHA-256 `c561d157a8dd4970bbcd8f6a0414eca7fa98db72893ef42dbe1e8afb4c00878c`) | None |
| Windows 98 SE | The "98 SE" column; `hidclass.sys` 4.10.0.2222 (23,520 bytes, SHA-256 `2432b4d46c3d9291b49f47fc035da182150d41cab46d938df5924f4603bbd9df`) | None |
| Windows ME | The "ME" column; `hidclass.sys` 4.90.3000.1 (25,584 bytes, SHA-256 `07b5d374224b17ac148cf328cccc2a8425fcbd8027a2ffaa9fc0de3f95d159cb`) | None |
| Windows 2000 SP4 | `ntoskrnl.exe` 5.00.2195.6717 (SHA-256 `80a8ccf2aa9dfb05408ac35d97fdb227c29f81cb329417eb1c43451f33b6271e`), `hal.dll` (`7c040e3792dbbbccab173e845da9a86bb8e753f2de07f007efba625a18be0d1a`), `hidclass.sys` 5.00.2195.6655 (`3bc911b579b691a9447428c2b7791938406705c30497803df25db9cf71846697`) | None |
| Windows XP SP3 | `ntoskrnl.exe` 5.1.2600.5512 (`6005a1a1db35481612ef76856a609954990f058bfc42dfa7b0d43402bf3f3dcf`), `hal.dll` (`77263ad2c7b56ca964f6055a21a303bf7f031794a8ab27d251d9d2888fe5cfba`), `hidclass.sys` 5.1.2600.5512 (`84a55432a7fbbd1b84ff8dd1bd84266747e4a88297bdaa84aad12f13b848bff2`) | None |
| Windows Vista SP2 x86 | `ntoskrnl.exe` 6.0.6002.18005 (`45c9cb0604b9da7ba15e8824ff4b446064ab40ffa8412679a49ec16eaf36f7fc`), `hal.dll` (`b6d9de353b13e61eaccdc41eb73043919b7f3cb232756233f0d732071023afe8`); `hidclass.sys` as WDK 7.1's library (`lib\wlh\i386`), the file itself not read | None |
| Windows XP x64 | `ntoskrnl.exe` 5.2.3790.3959 (`0415fa7f9319bb0c57bea7d439a5b73244bb5838510631c18222fbd081c878c0`), `hal.dll` (`7b7671166cde8cbb8af9ede79d0c4cd38208f77a5b59e7ba661d839a870a101e`); `hidclass.sys` as WDK 7.1's library (`lib\wnet\amd64`), the file itself not read | None |
| Windows Vista x64 | WDK 7.1's libraries only (`lib\wlh\amd64`: `ntoskrnl.lib`, `hal.lib`, `hidclass.lib`) | None |

What each name does on a system is not read by this. `[HID_Inst.NT]`, which the two NT INFs include, is a section of `input.inf` on 2000 SP4, XP SP3, XP x64 and Vista x86, as read there; Vista x64's was not read.

## The whole build

`scripts/build.ps1`, its 18 steps in two parts: steps 1 to 12 (the self-tests, the text check, the rdc-usb-core commit, the import check and every host suite, each test built again) passed on a clone of rdc-usb-core at the recorded commit `ff006f817e1d980ae860318822c56687e2487492`; that clone held no copy of WINUSB 1.4, so step 13, the storage arrival check, could not run there and the build stopped. Steps 13 to 18, the six arrival checks, were then run one by one with the same commands on a checkout of rdc-usb-core at `46435a5b746504b6a86edb1f8444900bfd0ddb0e`, which holds it: 0 failures each. Step 4 found no binary under `out\bin`; `rdcupad.sys` is checked by `build-pads.ps1`.

## Full configuration descriptor reads

For record 0018, section 10, `rdcupdwt` started a wired 360-protocol pad
on its fake USB stack with configurations of 1,024, 1,025 and 65,535
bytes. The interface and endpoints were at the end of the descriptor.
It checked the two request sizes, the exact pool allocation and its
release on return from start. Short or invalid headers, failed reads,
a short full reply, changes to the configuration value or total length,
and failed allocations stopped start without leaving an allocation or
selecting a configuration.
The suite started a pad with a 10-byte header, allocating exactly
`wTotalLength` bytes and leaving only the transfer IRPs allocated on
return from start, refused headers with `bLength` of 8 or above
`wTotalLength` after the first read with no allocation, and passed the
header with `bLength == wTotalLength == 32` to the parser after two
reads and a 32-byte allocation, where the empty descriptor walk
returned `STATUS_DEVICE_CONFIGURATION_ERROR` on start.

`scripts/test-pads.ps1 -RequireSim` passed on the build host. MSVC 6.0
at `/Od` and `/O2` and Open Watcom 2 each ran 5,298 parser and 246
front-end checks with zero failures. The WDK 7.1 simulator ran 16
tests successfully.
The suite caught all 26 altered source copies and all five altered INFs.
`scripts/check-padinf.ps1` and the pad arrival check also passed.

`scripts/build-pads.ps1 -Tools` passed for x86 (MSVC 6.0 and Windows
2000 DDK) and amd64 (WDK 7.1). The x86 imports passed both Windows 98
floors and the Windows 98 DDK library check. The amd64 imports passed
their own list. The x86 `-Trace` build also passed its import check.
The 65,535-byte read was verified only on the host fake.
