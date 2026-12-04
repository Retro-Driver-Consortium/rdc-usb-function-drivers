# USB Audio 3.0 and BADD: record 0050, step 5

Record 0050, section 17; task 7.12 remains open. Host tests and the build only; not read in a guest. The setting `RdcUsbAudioUac3` remained 0 by default at this step (record 0090 makes it 1 after the guest readings in `audio-uac3-guests.md`). The configuration is not changed and task 7.11's implicit feedback stays off.

## What is covered

`tests/host/rdcuauv3.c` reads each entity's fixed length at its minimum and one byte short, including the power-domain entity list; PCM plus raw data mapped from D6 to D31, a defined format the translation cannot carry (D5 DSD, D7-D31 and D32 MPEG-4 AAC ELD) leaving its alternate out rather than read as PCM, and the reserved D33-D63 dropped; each BADD profile's directions, widest channel counts, terminal types and the headset and speakerphone association; domains 10 and 11 both sent D0; and the existing cluster, framing, capacity, clock and hostile-descriptor cases. Mixer channels and processing controls remain opaque; side tone, insertion controls, domain membership and recovery times are not added.

`tests/host/rdcuautt.c` reads full 3.0 and BADD functions refused with the default setting and opened with 1. It checks cluster requests (a timeout, a device gone and a cancel each answering its own contract status, with one request made and nothing left), listed BADD rates, the power domains put to D0 before a 3.0 stream with a silent and a gone domain failing the start, translated descriptor storage retained after Attach and released at detach, and every 3.0 allocation refused in turn without a leak. Two altered copies: one frees the translated storage at Attach and must fail its lifetime check, one drops the power-domain call and must fail the domain order check.

The snapshot comparison uses `scripts/arrival-audio/audio-ranges.json`: 2 raw source files, 11 fact ranges and 37 contiguous authored regions, with reasons and pins. The files and their hashes are recorded in record 0050, section 17. No snapshot function body is copied.

## Checks

- `audio_arrival.py check`, with the usb-wdm-free clone at the recorded commit and WINUSB 1.4-pre named: 0 failures, including the 2 source hashes, 11 fact ranges and 37 authored regions.
- `audio_arrival.py self-test`: 30 cases, 0 failures, including altered source bytes, destination bytes, pins, references and region coverage.
- The 34 `rdcuaud3.c` mutant fragments each occur exactly once: 0 failures. This checks applicability only, not whether their executions are caught.
- `check-settings.py`: exit 0.
- `check-text.ps1`: 1,076 files, all ASCII with CRLF; `check-lists.ps1`: 57 ticked tasks, all summary sentences agree and every task number occurs once; `git diff --check`: no errors.

## Host suites and builds

Single runs, after this branch was brought up to date with the audio function table, the levels and USB MIDI 2.0.

| Run | Compiler legs | Result |
|---|---|---|
| `scripts/test-audio.ps1` (`rdcuauv3` among its tests) | MSVC 6.0 /Od, /O2, Open Watcom 2 | every test exit 0 with 0 build warnings and none FAIL, `rdcuauv3` 10,427 checks on each leg; 184 of 184 altered copies caught (MSVC 6.0 /Od) |
| `scripts/test-aucore.ps1` (`rdcuautt`) | MSVC 6.0, Open Watcom 2 | 662 checks, 0 failures each; 47 of 47 altered copies caught with each compiler |
| `scripts/test-aufe.ps1` | MSVC 6.0, Open Watcom 2 | 138 checks, 0 failures each; 29 of 29 with each compiler |
| `scripts/test-aufw.ps1` | MSVC 6.0 /Od and /O2, Open Watcom 2, WDK 7.1 amd64 | 665 checks, 0 failures each; 16 of 16 |
| `scripts/test-aufn.ps1` | the same four | 471 checks, 0 failures each; 11 of 11 |
| `scripts/test-midi.ps1` | MSVC 6.0, Open Watcom 2 | rdcumdt2 1,303, rdcumdte 8,857, rdcumdtp 461,436 and rdcumdtu 6,826 checks, 0 failures, on MSVC 6.0 /Od and /O2, Open Watcom 2 and WDK 7.1 amd64; 109 of 109 and 28 of 28 with each |
| `scripts/build-aufe.ps1`, `scripts/build-midi.ps1` | x86 MSVC 6.0 with the Windows 2000 DDK, amd64 WDK 7.1 | built; x86 within its import list and both Windows 98 floors, amd64 within its list |

The driver INF is left to the binding piece. Questions 1220 to 1224 are recorded as decided under the maintainers' standing instruction, an independent review to check them. Guest or model readings remain owed by task 7.12-R.
