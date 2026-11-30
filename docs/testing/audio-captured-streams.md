# The captured sets' topology and streams, the rate request and one second of packets, on the build host

Readings of design record 0017, section 10.6 (roadmap task 7.1): the task's list of host tests other than the engine's, the synthesizer's and the glue's, checked against the suites of tasks 7.8 and 7.9, with the cases those do not read written. Host program only: no device, no emulator, no driver loaded. The tests are deterministic, with no timing.

## The list and what the 7.8 and 7.9 suites already read

The task asks for the control topology and the streaming alternates parsed from captured descriptors, the choice of alternate and the sample rate request for a format, the explicit feedback value's format detected as the core does, and the packet sizes of an asynchronous and an adaptive endpoint over a second.

| Item | Already read by |
|---|---|
| `play2`'s and `brio100`'s topology, alternates, formats and picks (USB Audio 1.0) | `rdcuaut1` (its `Brio`, `Play2` and `Async` cases), on the captured sets |
| `sbx4`'s topology, alternates, clock paths, clocks, formats and picks (USB Audio 2.0) | `rdcuautd`, on `sbx4-config0` and `sbx4-xpconf` |
| `alc4080`'s and `cx31993m`'s parse and alternate count, and their part in implicit feedback | `rdcuauvt` (`Versions`) and `rdcuauvn` (`Pairing`), a few fields each, not the topology or the alternate list |
| `umtab`'s MIDI streaming descriptors | the MIDI core's `rdcumdtu` (task 7.9; `midi-umtab.md`) |
| USB Audio 3.0's layouts and BADD profiles | `rdcuauv3`, on layouts built by the test: no 3.0 set is captured, so no captured 3.0 case is added |
| the feedback value's lengths and the endpoint stride | `rdcuautr`, and `rdcuaut1`'s `Async` for a three-byte value |
| a feedback value in another format, detected | `rdcuauvn` (`Detect`, question 440) |
| the one-second packet sums at High Speed and the feedback cadence | `rdcuautr`'s 8,000-interval sums and `rdcuauvn`'s feedback and implicit-feedback cadences, on built layouts |

## What was missing, and is now `rdcuautq`

- The topology and streaming alternates of `alc4080` (67 alternates, three capture interfaces with two layouts each, three playback interfaces with twelve, twenty-one and ten, six clock sources, the streaming terminals' clock paths) and of `cx31993m` (three adaptive playback alternates, the feature and processing units, clock source 30), each field read from the set's own bytes.
- The sample-rate request for the alternate a format picked: `RdcuUacEndpointRate`, which no suite called, at `play2`'s playback and capture endpoints and `brio100`'s capture endpoint (SET_CUR 01h of the three-byte SAMPLING_FREQ_CONTROL, then GET_CUR 81h, and the refusals), and `RdcuUacClockSet` after a pick on `cx31993m`, the four-byte SET_CUR of clock source 30 checked in the hook, with the claim, the current-rate case, an out-of-range rate, a source that refuses RANGE, a SET answered and not moved, a refused SET and a device that stops answering. The source's range (8 to 96 kHz, step 1) and its current rate are the test's answers: a 2.0 descriptor does not hold them.
- The feedback format a captured endpoint carries: `play2`'s three-byte 10.14 endpoint at Full Speed (stride 3, four bytes refused in a packet) and `sbx4`'s four-byte 16.16 endpoint at High Speed (stride 4, a three-byte value refused). The detection of another format stays `rdcuauvn`'s.
- The packet sizes of one second at an asynchronous endpoint (`sbx4` at High Speed: 28 bytes a microframe, 56,000 frames of capacity over the 48,000 the device keeps; `play2` at Full Speed: 196 bytes a millisecond, 49,000 frames) and at an adaptive one (`cx31993m`: 24 bytes a microframe, exactly 48,000 frames; at 96 kHz and 24 bits, 72 bytes and exactly 96,000), each summed packet by packet with the cadence's own sum for the same second beside it.

## What was run

- **This repository:** branch `wt/au71`, the commit that adds this record.
- **The arrival self-test:** `python scripts/arrival-audio/audio_arrival.py self-test`, 21 cases, 0 failures. `check` itself was not run: it reads the captured sets and the engine's sources from a clone of usb-wdm-free, and no clone is at the path it uses in this worktree.
- **`rdcuautq`, under gcc:** built and run on the build host with gcc, 32-bit and 64-bit, C99, `-pedantic -Wall -Wextra -Werror`, one warning class left out: 26,351 checks, 0 failures, exit 0, each word size. The command is `gcc -m32 -std=c99 -pedantic -Wall -Wextra -Werror -Wno-unused-parameter -Wno-misleading-indentation -g -O0 -Isrc/class/audio -Itests/host <the plan part's sources> -o rdcuautq`, then `rdcuautq tests/host/captured`; with `-m64` for the other word size. The sources are `scripts/test-audio.ps1` part `plan`'s (`Add-Program "rdcuautq"`). The one class left out, `-Wno-misleading-indentation`, is the pre-existing core's, not this test's: `src/class/audio/rdcuauct.c` writes `if (...) ...;break;` on one line, which `-Wall` reads as mis-indented. The build is C99, not C90, for the same reason of scope: the pre-existing `src/class/audio/rdcuauct.h` holds a `long long` (`UAC_CTL_INT`), a type C90 does not have; neither file is this branch's. Under `-std=c89` the link fails on that `long long` and on the same mis-indentation, both pre-existing; the test's unused-function warning is gone. The test's own source contributes no warning: `rdcuautq.c` includes `tests/host/rdcuautx.h`, the check counters, the `VX` macro and the captured-set loader, which `rdcuauvx.h` also includes, so no unused vector function is built.
- **`scripts/test-audio.ps1 -Part plan`, MSVC 6.0 and Open Watcom 2:** run on the build host with the kits found through `tools\`. The first run stopped the MSVC 6.0 builds at `/W4 /WX` on one warning of this test, C4018 at `VX(RdcuUacPlanSync(a) == AlcIf[k].Sync)` (the macro's `int` beside an `unsigned int` field), now cast. Then: `msvc6-Od`, `msvc6-O2` and `ow` each 26,351 checks, 0 failures, 0 build warnings.
- **Altered copies of the rate request:** `RdcuUacEndpointRate` (`src/class/audio/rdcuauck.c`), which no suite called before this one, altered four ways (the rate's third byte not sent, the endpoint's frequency control not looked at, GET_CUR sent as 01h, the device's answer not read), each built with `rdcuautq` under gcc `-m32` as above and run: 4 of 4 failed. The third byte is held by a rate past 16 bits (96 kHz) given to an alternate of the captured sets, whose own rates all fit 16 bits.

## Not read

No device and no emulator took part. The adaptive endpoint's rate is the nominal one; no device's clock correction has been read. No capture, playback or clock request has reached a device.
