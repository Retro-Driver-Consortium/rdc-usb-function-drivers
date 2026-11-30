# The platform answer, on the build host

What was run for design record 0021 (task 0.13), on the build host: no guest, no machine, no emulator. Sources: this branch, `src/common/rdcuplat.h` and `rdcuplat.c` (SHA-256 in the record, section 8).

| Run | Result |
|---|---|
| `scripts/test-plat.ps1`, MSVC 6.0 x86, C `/Za /Od` | 37 checks, 0 failures |
| the same, C `/Za /O2` | 37 checks, 0 failures |
| the same, C++ `/O2` | 37 checks, 0 failures |
| the same, WDK 7.1 amd64 `/O2` | 32 checks, 0 failures |
| altered copies of `rdcuplat.c` | 25 of 25 caught (one by a fault: a copy that reads where there is no path) |
| the uses in `uacusb.c` and `uacwdm.cpp` | 0 faults; 9 of 9 altered uses caught |
| `scripts/arrival-test-uac1/uac1_arrival.py check` | 0 failures (65 edits) |
| `scripts/test-uac1.ps1` | passed; 9 of 9 mutants caught |
| `scripts/build-test.ps1` | `rdcuuac1.sys`, 68,896 bytes; 68,672 before; imports within its list and both Windows 98 floors, the same names |

**Objects before and after,** the same compiler and flags, their disassembly compared with the addresses left out: `uacusb.obj` differs at the two sites (the import's call, its two arguments and the byte test replaced by a call of the helper and a test of its result; the third site is under `#ifndef UAC_V1`) and in branch displacements moved by them; `uacwdm.obj` at its two sites and at `DriverEntry`'s new first call. `uacdesc`, `uacplan`, `uac1desc`, `uac1model`, `uacfmt`, `uaccap`, `uaclevel`, `uacvol`, `uacctl`, `uacrate`, `uactopo` and `uacconv` are byte for byte the same but for the time stamp. `rdcuplat.obj` holds `mov word ptr [ebp-2],cs`.

**Not read:** any system. `uac2`'s build (no `UAC_V1`), the only one that compiles the third site of `uacusb.c`, is not built here.
