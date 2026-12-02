# The sound engine, the synthesizer and the glue, on the build host

Readings of design record 0017, section 10 (roadmap tasks 7.1, 7.3 and 7.4): WINUSB 1.4-pre's sound engine and General MIDI synthesizer as they arrived in `src/class/audio`, and the glue of question 218. Host programs only: no device, no emulator, no driver loaded; host-only, not visible in a guest (nothing here runs in one until the core's stream engine, task 7.10, and a host build it). The tests are deterministic; the clock is the test's own.

## What was run

Record 0073 retired the WINUSB source comparison and source-only audio replay described below.

- **Earlier readings** used branch `wt/lanea2`.
- **WINUSB 1.4-pre:** `src/core/aeng.c`, `synth.c`, `synthtab.h`, `srctab.h` and `audio.h`, each held to the SHA-256 of `scripts/arrival-audio/engine-files.json`, from a copy of it named by `RDCU_WINUSB14PRE`; and eight files for the former `winusb` replay in `scripts/test-audio.ps1`.
- **usb-wdm-free:** commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b`, a clone named by `RDCU_WDMFREE`, for the other parts of the script.
- **Compilers** were MSVC 6.0 `/W4 /WX /MD` at `/Od` and `/O2`, and Open Watcom 2 `wcl386 -w3 -we`. The earlier work also used gcc in WSL (`-m32 -Wall -Wextra`) while iterating.
- **The run** used the default compiler and part lists of `scripts/test-audio.ps1`.

The host programs use each selected compiler. The altered copies use the first compiler in the list, MSVC 6.0 `/Od` by default. A warning fails the build, and only a failing test of a successfully built copy counts as a catch.

## The arrival

`scripts/arrival-audio/audio_arrival.py check --source-repo <clone> --winusb14-dir <copy>`: the engine's candidate, 5 files, 2,682 lines, 9 held ranges left out, compared with WINUSB 1.4-pre, 0 differences; its range map, 5 files, 22 ranges, 3 renames, 51 edits, 0 failures, each of its five destinations 0 differences; the captured sets, the candidate `audio-tests` and the first range map as before, 0 failures. `self-test`: 21 cases, 0 failures (ten of the engine's candidate: a held line in the candidate, a held line in place of its neighbour, a line dropped, the source changed, a held range's pin wrong, held ranges overlapping, one past the end, one with no question, and the two that must pass).

## The engine (task 7.3): `tests/host/rdcuaute.c`

On a fake device of 64 KiB rings at 48 kHz and a fake host; the engine mixes 70 ms ahead, so the first mixed frame lands 13,440 bytes into the device's ring.

| Vector | Read |
|---|---|
| A 16-bit stereo stream at the device's rate | Every frame of 1,024 as written; the first and the last frame of the lead before it silent |
| Two streams | Their sum, frame by frame |
| The soft limit: sums of 28672, 28673, 30000, 40000, 60000 and -40000 | 28672, 28673, 29675, 31680, 32294 and -31680, as `32767 - 16769025 / (v - 28672 + 4095)` gives |
| A stream's volume 0x7FFF; the wave control 0x4000; the master muted | Half (20000 to 10000, -20001 to -10001); 20000 to 5000, -20001 to -5001; 0 and -1, the device told 0 for the master, then all of it again |
| Formats: 8-bit, 24-bit, 32-bit, float (0.5, -0.25; 2.0, -1.0), six channels | 16384 both sides from 0xC0 mono; the upper 16 bits; the upper 16 bits; 16384 and -8192; 32767 and -32767 as 30720 and -30720 after the limit; the first two channels |
| 44.1 kHz into 48 kHz, a constant 10000 | 9999 and -10000 from the 17th frame on (each phase's taps sum to 32767); 4410 frames became 4801 frames that are not silent, all taken from the ring, the underrun then flagged |
| 44.1 kHz into 48 kHz, a 1 kHz tone of 10000 | 198 zero crossings in 4,760 frames (198.3 expected), peaks 9994 and -9995 |
| 96 kHz into 48 kHz (the table for 2:1) | A 40 kHz tone of 10000 peaks at 2; a 6 kHz one at 9996 |
| 22.05 kHz into 48 kHz, a fixed walk of 2,205 frames | CRC-32 `7e2b20d5` of 4,800 output frames |
| Capture into mono, 24-bit stereo, float with four channels, a ring of 16 frames | The mean of the two sides; a zero byte then the 16 bits; 1000 as `0x3CFA0000`, channels 3 and 4 zero; 16 frames taken, the rest an overrun, cleared by a reset |
| The requests | Refused: 12 bits, float at 16 bits, 0 and 9 channels, 1999 and 384001 Hz, no ring at the address, a ring that is not whole frames, no such device; taken at 2000 and 384000 Hz; 32 streams, a 33rd busy; a closed stream's number refused, then given again; a device with no recording side refused for recording; a device registered again keeps its number; the ninth finds no room |
| Service | The underrun once the ring is empty; every byte heard once the device has played past it; the idle stop after more than 2,000 ms, not at 2,000 |
| A device with no playback ring, then one with no playback rate (record 0017, section 10.1, the table of divisors) | A wave stream refused (`WINE_NODEV`), a recording stream taken and started; a real-time stream and a DirectSound buffer refused (-1); MIDI to the synthesizer and through `aeng_midi`, a mixer change, a poll and a tick start no playback |
| The attenuation | 32767: 602; 6553: 2000; 655: 4000; 1: 9632 (1/100 dB; 20 log10(65535 / v) gives 602.07, 2000.07, 4000.46, 9632.95) |

## The synthesizer (task 7.4): `tests/host/rdcuauts.c`

A sequence of 1.5 s (a piano chord, a string note bent and panned, a bass drum and a closed hi-hat, all off) rendered in blocks of 10 ms: at 48 kHz CRC-32 `780bf74d`, peak 5621; at 44.1 kHz `9a013e38`, peak 5569, both in the program's first two runs of the sequence. Silence before the first note and 3 s after all notes off; a note hard left peaks 1995 left and 1 right, hard right 0 and 1995 (after 10 ms, so that the low pass's remainder of the case before has gone); two notes of a sustaining instrument ended by one status byte and two pairs of data bytes, and not ended without the second pair; data bytes with no status are no message; busy 999 ms after the time a note began was taken (the clock with its low bit set) and not at 1,000 ms; nothing rendered when off.

Two facts of `synth.c` as it is (record 0017, section 10.5): the noise generator, the vibrato's phase and the output's low pass are not cleared by a new start of the engine, so the sequence rendered a third time differs from the first, which the test checks; and the low pass can hold one unit with nothing sounding.

## The glue (task 7.1): `tests/host/rdcuautg.c`

On a fake function standing for the core's stream engine: refused with no direction; registered as device 0, playback, recording and the synthesizer; with no master volume of its own, a change of the master or the mute not given to it; every volume and the source given to the function at registration, the master not (the engine does it); silence while nothing runs; a stream's 2,400 frames reach the function's playback as written after the 70 ms lead; the wave volume reaches the function; a note of the synthesizer heard through the glue (19,106 samples of 19,200 not silent); 100 captured frames reach a recording stream as given; the capture position wraps at the ring's end; a source the function has is selected, one it has not is not; removal stops both directions, flags the stream's ring gone and plays nothing more; an input source chosen while it is gone is kept and the function not called, and given to it when it is attached again; a second function attached beside it, detached and attached again, keeps its number (1), its wave volume and the synthesizer, and a stream on it is heard there at that volume (8000 at 0x3000 as 1500, -8000 as -1501); the first attached again keeps its number 0; the engine shut down while both are held; after a shutdown, and after a detach, a function with no playback side where the synthesizer played is not started for MIDI; a function with its own master volume is given the master, and muted; a function with a MIDI output takes MIDI in place of the synthesizer; a function that does not start leaves the direction stopped. A stream kept open while its device came back with the other side only is reset without a resampler of rate 0, refused a start and closed. A real-time stream and a primary and a secondary DirectSound buffer kept the same way start nothing and set no resampler, the buffer's format refused.

A test-side observation, single and not read further: with a stream's values written by an inline loop of `(int)k * step - base`, MSVC 6.0 at `/O2` built programs whose filling loop left one frame in the ring (`rdcuaute`: 4 bytes written of 8,000; `rdcuautg`: silence after the first frame), while the same tests at `/Od`, with Open Watcom 2 and with gcc passed, and `rdcuautg` compiled at `/Od` with the modules at `/O2` passed. The listing of `rdcuaute.c` at `/O2` holds none of the constant compares the codegen part looks for. The values are now made by a function (`Ramp`) in both tests, and both pass at `/O2`.

## Results

`scripts/test-audio.ps1` with the default compiler and part lists exited 0. All 21 host programs passed without build warnings on each of MSVC 6.0 `/Od`, MSVC 6.0 `/O2` and Open Watcom 2. `rdcuaute` ran 226 checks, `rdcuauts` 24 and `rdcuautg` 75, with identical checksums across the three builds. The `codegen` part read 75 listings, including `rdcuauen.c`, `rdcuausy.c` and `rdcuaugl.c`, and found zero constant compares. Its control found one, and `rdcuauto` passed at `/Od` and failed at `/O2` as expected.

## Altered copies

Thirty-two, in `scripts/audio-mutants.ps1`, each built with MSVC 6.0 `/Od` and run by its program, which must fail: in the engine the limit's knee, the taps' scale, the stream's gain, the mono mean, the overrun's bound, the idle stop's bound, the underrun flag, the float scale, the lowest rate, the attenuation's factor, the source given to a device that is gone, the synthesizer's device kept across a shutdown, a start and a reset on a direction that is gone, a DirectSound start, a DirectSound format and a real-time rate on a device with no playback side, a direction started with no ring or rate, the rate left out of the test of a direction, a real-time stream opened on a device with no playback side; in the synthesizer the pan, running status, the low pass's coefficient, the off switch, the busy time; in the glue the silence when not running, the capture position, a refused start, the master volume, the recording side, a function attached again taken as new, the master given to a function without one.

MSVC 6.0 `/Od` caught 184 of 184 altered copies in the same run, including the thirty-two listed above. In one earlier run, MSVC stopped with error C1900 (a mismatch between its passes' versions) when building `detect-packet-bounds` from `rdcuaufb.c`, and the script exited 1. The copy built and was caught in every other recorded run.
