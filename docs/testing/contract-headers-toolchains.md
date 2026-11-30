# The contract's three headers after each kit's headers

A short note on roadmap task 1.2 (design record 0002, sections 10 and 11;
questions 906 to 908): the compile-only check added to `scripts/test-contract.ps1`
for the three headers of `src/include`, and what was read of it. The first two
readings below were taken where no kit's compiler could be run; the toolchain
reading is the last section.

## What the check does

`scripts/test-contract.ps1` compiles `tests/compile/rdcuclhdr.c`, which
includes the kit's `ntddk.h` first where a kit is used and then one of the
three headers named by `RDCUCL_HDR_LE`, `RDCUCL_HDR_SV` or `RDCUCL_HDR_EN`.
Each header is compiled on each of five legs, the first four the compilers of
question 17 and the last the compiler they share:

- `w2k`: MSVC 6.0 with the Windows 2000 DDK's `ntddk.h` first.
- `nt4`: MSVC 6.0 with the NT 4.0 DDK's `ntddk.h` first.
- `wdk71`: WDK 7.1's amd64 compiler with its `ntddk.h` first.
- `ow`: Open Watcom 2's `wcc386`, no kit header.
- `msvc6`: MSVC 6.0, no kit header.

The legs are `-HeaderKit` (all five by default); a leg whose kit is not found
stops the run, and `-NoHeaders` skips the check. On every leg a copy of the
three headers with `typedef short ULONG;` planted after `rdcutypes.h`'s include
in `rdcuclle.h` is compiled as well and must fail, which shows the leg reports
a clash rather than passing a file it did not read.

## What was read

The compile-only unit compiled with gcc under WSL, a compiler of no leg, as
C89: `-m32 -std=c89 -pedantic -Wall -Wextra -Werror`, once with each of
`RDCUCL_HDR_LE`, `RDCUCL_HDR_SV` and `RDCUCL_HDR_EN`: 3 of 3 compiled, no
warning. The planted copy, with the same flags and `RDCUCL_HDR_EN`, failed
with `conflicting types for 'ULONG'`: 1 of 1 caught.

## What was not read when the check was written

The four toolchain legs task 1.2 asks for, and the planted clash on each: the
Windows 2000 DDK and the NT 4.0 DDK with MSVC 6.0, WDK 7.1 for amd64, and
Open Watcom 2. The check was not run: `scripts/test-contract.ps1` could not be
run where this was written (a nested PowerShell process is refused), and no
local compiler could be invoked there either. Task 1.2 stays open; the
roadmap line says the same.

To take the readings: link the kits as `tools\MSVC600`, `tools\ntddk`,
`tools\nt4ddk`, `tools\WinDDK71` and `tools\watcom` (or name them with the
variables of `docs/build-and-test.md`), then run
`powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-contract.ps1`,
or `scripts\build.ps1`, whose contract step runs it. The run prints one line
for each header of each leg and one for each planted clash, then
`headers: N of N compiled, N of N planted clashes caught`.

## The first run, at the batch that merged this check

The check was first run when its branch was merged with the rest of the batch, against rdc-usb-core at contract 0.17: the headers compiled on every leg (15 of 15: MSVC 6.0, the Windows 2000 DDK, the NT 4.0 DDK, WDK 7.1 for amd64 and Open Watcom 2, each for the three headers) and the planted clash was caught on all 5 legs, after two faults of the check itself were fixed: the plant is now `typedef short ULONG;`, since `typedef int ULONG;` is only a benign redefinition on MSVC 6.0 and its error does not name `ULONG`, and `tests/compile/rdcuclhdr.c` now holds one external definition, which Open Watcom 2's strict mode asks of a unit. The suite's altered copies were all caught on MSVC 6.0 and Open Watcom 2 (197 of 197 on Open Watcom 2). Single reading, on the build host.
