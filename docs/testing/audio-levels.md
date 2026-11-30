# Audio levels and recording source

Record 0043, section 13; roadmap tasks 7.2 and 7.10, both unticked.

## What was run

The table's mixer calls, the playback level engine's hooks, the hardware capture levels and the selector, the pure control graph, the PortCls property handlers and the gated glue (record 0043, section 13), read by the cases in `tests/host/rdcuautt.c`, `rdcuautf.c` and `rdcuaufw.c`, with altered copies in their three scripts; the image build links the added modules. Host tests and the build only; not read in a guest. Single runs.

| Run | Result |
|---|---|
| `scripts/test-aucore.ps1` (`rdcuautt`), MSVC 6.0 and Open Watcom 2 | 585 checks, 0 failures, 0 build warnings each; 45 of 45 altered copies caught with each compiler |
| `scripts/test-aufe.ps1` (`rdcuautf`), MSVC 6.0 and Open Watcom 2 | 138 checks, 0 failures, 0 build warnings each; 29 of 29 altered copies caught with each compiler |
| `scripts/test-aufw.ps1` (`rdcuaufw`), MSVC 6.0 `/Od` and `/O2`, Open Watcom 2 | 581 checks, 0 failures each; 13 of 13 altered copies caught |
| `scripts/test-audio.ps1`, 21 tests each with MSVC 6.0 `/Od`, `/O2` and Open Watcom 2 | every test exit 0 with 0 build warnings, every check line PASS and none FAIL; 179 of 179 altered copies caught (MSVC 6.0 `/Od`) |
| `scripts/build-aufe.ps1`, `rdcuaud.sys` x86 (MSVC 6.0 with the Windows 2000 DDK) and amd64 (WDK 7.1) | both built; x86 within its import list and both Windows 98 floors, amd64 within its list |
| `scripts/check-text.ps1`, `scripts/check-lists.ps1` | passed |

## Cases covered

The table vectors describe USB Audio 1.0 and 2.0 functions with render and
capture Feature Units, master and channel volumes with different ranges,
a two-input and a three-input selector, and a fixed source. They check
request encodings, coalesced pending values, KS conversions, source types,
refused and short requests, source changes, restoration after suspend and a
peer reset, the hardware-only capture path, and software render mute where
there is no Feature Unit. A 128 ms queue case completes both directions
through the fake host's wait hook during a hardware gain increase and asks
that both engines keep retiring transfers throughout the wait.

The pure graph cases cover each combination of capture volume, mute and
source count, the capture-only SUM stub, the eight-source capacity, bad
MUX inputs, PCM attenuation and attenuation before float wire conversion.
The glue cases cover discovery, ranges, SET and GET through the executor,
a bad channel, the closed gate and cleanup.

Not read: any system, PortCls, KS, a mixer program or a device; the guest readings are owed.
