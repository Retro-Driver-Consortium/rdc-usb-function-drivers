# Host suites with warnings as errors

The Open Watcom host builds in the suites below use `-we` with their existing
warning levels. The serial suite's combined build uses `-w3 -we` and its
standalone source checks use `-wx -we`. The contract's standalone header
checks also use `-wx -we`. The MSVC builds of the altered copies use `/WX`.
Older test records give the flags used for their own readings.

Each runtime altered copy builds before the executable is run. The
contract's planted header clashes are compile-time checks and must fail at
the deliberate conflicting declaration.

## Storage and adapter host builds

The compiler logs are checked as well as the exit codes. The native NT DOS
link resolver and the Windows 95 HID hook checks use MSVC with `/W4 /WX`.
The other builds keep their existing warning levels, with
`/WX` on MSVC and `-we` on Open Watcom. Host executables have their manifests
checked at launch, as in record 0077.

| Suite | Checks built |
|---|---|
| `test-95port.ps1` | Windows 95 HID port and VxD-side checks |
| `test-msbr.ps1` | Storage boot bridge and its altered headers |
| `test-msis.ps1` | Storage I/O Supervisor side |
| `test-msnl.ps1` | Native NT DOS link export resolver |
| `test-msnt.ps1` | NT storage side, then the native link resolver suite |
| `test-mswd.ps1` | Storage WDM front end |
| `test-urbad.ps1` | URB adapter |

A boot bridge header altered to trip an assertion must fail at the named
`RDCU_TYPES_ASSERT`. A warning or an unrelated error fails the suite.

## Build-host readings

Build inputs are from commit `c3598df460e376b2cd522f8a1162e882d6565950`.
The build host was Windows x64 (build 26300). The compilers were MSVC 6.0
(`cl` 12.00.8804) and Open Watcom 2.0 beta (64-bit host tools from
commit `384387dcd4e58e7ad0f447fc2d89678274f1e810`). The contract header
checks also used WDK 7.1 (`cl` 15.00.30729.207).

The 18 suites ran with their default build arguments and `-Rebuild`. Each
exited 0. The final output folders contained 5,319 `.log`, `.err` and `.out`
files with zero warning lines.

| Suite | Runtime altered copies caught |
|---|---:|
| `test-aucore.ps1` | 102/102 |
| `test-aues.ps1` | 124/124 |
| `test-aufe.ps1` | 58/58 |
| `test-aufn.ps1` | 12/12 |
| `test-aufw.ps1` | 16/16 |
| `test-cdrom.ps1` | - |
| `test-contract.ps1` | 432/432 |
| `test-hid.ps1` | - |
| `test-midi.ps1` | 548/548 |
| `test-printer.ps1` | 174/174 |
| `test-prnmon.ps1` | 16/16 |
| `test-serial.ps1` | 276/276 |
| `test-uas.ps1` | 310/310 |
| `test-video.ps1` | 232/232 |
| `test-videofe.ps1` | 56/56 |
| `test-videofl.ps1` | 50/50 |
| `test-videopc.ps1` | 84/84 |
| `test-videosm.ps1` | 112/112 |

The contract suite also compiled 15 header checks and caught all five planted
header clashes at the conflicting declaration.
