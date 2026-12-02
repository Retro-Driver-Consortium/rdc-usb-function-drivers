# The audio vectors and the merged audio core, on the build host

Readings of design record 0017, sections 4 and 5 (roadmap tasks 7.6 and 7.8): one set of vectors on both audio code bases, and the core's modules. Host programs only: no device, no emulator, no driver loaded. The tests are deterministic, with no timing.

## What was run

- **This repository:** branch `wt/audiocore`.
- **usb-wdm-free:** commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b`: the candidates in this repository; and, read from a clone as blobs, each held to its SHA-256, `logi0a64.bin` and the recorded levels of its simulated devices `hs24` and `x4full` (questions 356 and 384; no recorded level of `cx31993m`).
- **WINUSB 1.4-pre:** `src/nt/src/usbaudio.c` (SHA-256 `8602cc4890096b1f8198ad589657dd03fa4b0c186adab2a9a615e0f440e1aab0`) and the seven headers it includes, checked by SHA-256 in the former WINUSB replay of `scripts/test-audio.ps1` (question 382). Record 0073 retired this replay.
- **Compilers in that reading:** MSVC 6.0 `/W4 /WX /MD`, `/Od` and `/O2`; Open Watcom 2 `wcl386 -w3`; `usbaudio.c` with Open Watcom alone (it needs a 64-bit type by a name MSVC 6.0 does not have).
- **The vectors** (`tests/host/rdcuauvx.h`): layouts of USB Audio 1.0 and 2.0 built from the specifications' tables, the captured sets (`tests/host/captured`), and a fake device that answers the class requests.

## The arrival

`scripts/arrival-audio/audio_arrival.py check`: the captured sets, 15 files, 9,145 bytes, 0 differences from their blobs; the candidate `audio-tests`, 7 files, 3,661 lines, one line rewritten, 0 differences; the range map, 0 failures. `self-test`: 11 cases, 0 failures.

## The vectors on both code bases (task 7.6)

The historical WINUSB replay on `usbaudio.c` ran 44 checks. Each states what the file does, so it passes while the defect is there. `rdcuaubt` on usb-wdm-free's shared files as they arrived: 194 checks for 2.0, 120 for 1.0 (with `UAC_V1`), with each compiler and each option.

| Vector | `usbaudio.c` | usb-wdm-free, as arrived |
|---|---|---|
| Defect 1: a rate range of 1 to 4294967295 in steps of 2147483648 | Never ends (stopped after 2,000,000 counted steps) | Ends, no rate, four requests; each of 216 triples of six extreme values ends within four requests, no rate outside 8 to 384 kHz (`rdcuaubc`, below) |
| Defect 2: 96 kHz, a first alternate too small | Taken, every packet cut to 9 frames of 12 | The alternate that fits |
| Defect 3: a multiplier of 2; a read-only clock at another rate | The multiplier unread, played as 1/1; the stream runs on | The multiplier read, 1/1 alone used; the read-only clock used at its own rate alone, nothing set |
| Defect 4: a second stream on one clock | Moves the clock | Refused, the clock not moved; reported as no path (`STATUS_NOT_SUPPORTED`), not as busy |
| Defect 5: a mute refused by the unit nearest the jack | No other unit touched, no volume | The level engine's own tests |
| Defect 6: two outputs | The last alternate's terminal decides the path (terminal 11; `sbx4`: 17) | A terminal each, each with its own path (`sbx4`: 3 and 17) |
| Defect 7: a stalled MIDI IN; a full MIDI ring | Not submitted again; events lost | The MIDI core's (task 7.9) |
| Defect 8: nine subranges | The ninth absent | A ninth subrange used; forty, more than its 32: the source not used, no rate |
| A synchronous OUT beside a second IN data endpoint | Taken as its feedback, 2.0 and 1.0 | The alternate is left out |
| `alc4080` | 16 playback and 16 capture alternates kept, of several interfaces in one list | 67 alternates, one left out, 3 playback and 3 capture terminals |
| A wrong total in the AC header | Taken | The function refused, both versions (question 355 changes it) |
| One malformed alternate, 2.0 | That alternate not taken | The function refused (question 355 changes it) |
| A-law of USB Audio 2.0 | Taken raw | Left out |
| 44.1 and 88.2 kHz, high speed, 10 s | One frame short | Exact |
| 48, 96 and 192 kHz, high speed; every rate at full speed | Exact at high speed; at most one frame short at full | Exact |
| Feedback as 10.14 in 4 bytes at high speed | Found by shifting | Refused |
| Feedback a quarter above nominal | Taken | Refused |
| Feedback lost | The last value for ever | A keepalive; the caller's deadline (`uacwatch.h`) |
| Implicit feedback alone | Paired | Not offered |

## The clock vectors on the base's walk (task 7.6)

The clock walk, its claims and its set sequence are in `uacusb.c`, a kernel file, which `rdcuaubt` does not build. `rdcuaubc` runs them as the file has them: `scripts/test-audio.ps1` (part `base`) copies the walk's lines from the repository's `src/test/audio/common/uacusb.c` (SHA-256 `c637912aba2a5a0a2a795df9fa7d88b08841a82fb14fd4d81607b535aa5f8894`, checked before each run), lines 32-33, 182, 197-212, 578-789, 812-843, 938-1038 and 1093-1162, the USB Audio 2.0 branches, unchanged and each under a `#line` of the file's own numbering, after `tests/host/rdcuaubk.h`, which is written here and supplies what they need of the kernel: 32-bit `ULONG` on every compiler, a class request answered by the fake device of `rdcuauvx.h` in place of a URB, the gate inactive (a null gate here; `uacusb.c` has it inactive always on 98 SE and ME, its lines 263-264), and a stand-in `UAC_USB` holding only the members `SetClock` uses. The two BOOLEAN casts recorded in the uac1 arrival map are at lines 651 and 968 of the repository file. They resolve MSVC's C4244 conversion warning at its source.

- **This repository:** branch `wt/fd-wclean`, commit `6155eb94265f58e93b8e1a4a4577a4b7f68520a8`.
- **Compilers:** MSVC 6.0 `/W4 /WX /MD`, `/Od` and `/O2`, and Open Watcom 2 `wcl386 -w3 -we`.
- **Result:** 752 checks, exit 0, no warnings on each compiler leg.
- **Earlier reading:** The `wt/lanea` run also passed 752 checks while iterating with gcc and the address and undefined-behaviour sanitizers stopping at the first fault.

| Vector | The repository's clock walk |
|---|---|
| Defect 1, and every triple of six extreme values (216) | Ends within four requests, no rate outside 8 to 384 kHz; the endless range gives no rate |
| A step wider than the span from below 8 kHz | No rate invented |
| Defect 3 | The multiplier read (two requests), 1/1 alone used: at 2/1 no rate and no path, at 0/0 no path; a source that cannot be set used at its own rate alone, nothing set |
| Defect 4 | Refused, the clock not moved, two streams at one rate together; a selector another stream holds is not moved; the refusal is `STATUS_NOT_SUPPORTED`, the walk's `PathFree` finding no free path, where the core answers busy (record 0017, section 9.1) |
| Defect 8 | Nine subranges, and 32, used; forty: the source refused, no rate (the core uses the first 32, question 386) |
| A source that refuses RANGE | Not used, whatever its current frequency (the core uses that frequency alone, question 385) |
| A clock loop | Ends, two requests at most |

**Altered copies:** five copies of the walk's unit (`base-walk-*` in `scripts/audio-mutants.ps1`): 32 subranges made 8, the multiplier not read, another stream's path not refused, a claim not given back, a rate outside 8 to 384 kHz kept; each caught by `rdcuaubc`, MSVC 6.0 `/Od`, in the run of every part below.

## The modules, renamed only (task 7.8, first step)

As read then; `UAC_V1` is gone since (section 9.3 of the record).

`src/class/audio` as the range map makes it, `UAC_V1` still at compile time, the tests of usb-wdm-free carried with it: `rdcuautd` 6,496 assertions and 1,143 byte mutations, `rdcuautv` 525,491, `rdcuautr` 108,583, `rdcuautw` 500,107, `rdcuautk` 9,613,940, `rdcuautl` 1,079 with the six recorded replays identical (35 with `UAC_V1`), `rdcuautc` 609 (489 with `UAC_V1`), `rdcuaut1` 565,533; every program with MSVC 6.0 `/Od` and `/O2` and Open Watcom, exit 0, no warning. `rdcuautk`'s harness is kept unoptimized, as usb-wdm-free builds it, for the reason next.

## A code generation fault of MSVC 6.0, in a harness

With the harness of `rdcuautk` at `/O1`, `/O2` or `/Og` alone, its first RANGE check fails; with the harness at `/Od`, `/Ot`, `/Oi` or `/Ob1` it passes; what the core is built with (`/Od`, `/O1`, `/O2`, `/Ox`, each tried with each) makes no difference. The compiler's listing shows why: the loop `for(i=0;i<n;i++)` inside the loop over `n`, whose body takes `3*i+2`, is entered on a compare of a derived counter with -1 and an unsigned "below or equal", which is true of every number, so the loop never runs and the triplets are not written. The response the core then refuses is the stale buffer (`01 00 00 00 ff`). The harness has no undefined behaviour there: built with gcc at `-O0`, `-O2` and `-O3` with the address and undefined-behaviour sanitizers stopping at the first fault, it passes its 9,613,940 checks. It is a fault of `cl` 12.00 in the harness, not of the carried code.

A driver is built with the same compiler, so the core's own code was read for the same fault: `scripts/test-audio.ps1 -Part codegen` compiles every module at `/O1`, `/O2` and `/Ox` and looks in each listing for an unsigned compare whose answer is constant (with -1 then `jbe` or `ja`; with 0 then `jb` or `jae`). None found; the harness, as a control, is found. The fault itself is kept reproducible: `tests/host/rdcuauto.c` is the loop cut out, calling nothing of the core; it passes at `/Od` and fails at `/O1`, `/O2` and `/Og` (72 of 72 responses not as written), and the codegen part expects `/Od` to pass and `/O2` to fail. The expression that fails in the harness itself is `CHECK(RdcuUacCtlRange(b,len,width,sign,&range))`, its first use, at width 1, sign 0, one subrange. The scan reads for that fault alone; the core's own tests at `/O2` are the rest of the evidence.

## The merged core on the vectors (task 7.8, record 0017, section 9)

`rdcuauvt`, with MSVC 6.0 `/Od` and `/O2`, Open Watcom, and gcc with the address and undefined-behaviour sanitizers stopping at the first fault: 3,703 checks, exit 0, no warning.

| Vector | The merged core |
|---|---|
| Defect 1, and every triple of six extreme values (216) | Ends within four requests, no rate outside 8 to 384 kHz |
| A step wider than the span from below 8 kHz | No rate invented |
| Defect 2 | The alternate that fits |
| Defect 3 | The multiplier read, 1/1 alone used; a source that cannot be set used at its own rate alone |
| Defect 4 | Refused as busy, the clock not moved, two streams at one rate together |
| Defect 6 | `sbx4`: terminals 3 and 17; a jack and a volume path for each |
| Defect 8 | A ninth subrange used; forty: the first 32 |
| A source that refuses RANGE (its count, or the whole) | Its current frequency alone; a malformed answer not used |
| A selector, a source, that answers a SET and does not move | Refused, nothing held |
| A clock loop | Two requests at most |
| A device that stops answering, at each request in turn | That request the last, nothing held |
| A wrong AC total; each of seven faults of one alternate | That alternate out, the rest kept |
| Every byte of one alternate changed five ways, each descriptor of it made a framed two-byte one, 2.0 and 1.0, through `RdcuUacOpen` | The function opens with the other alternate in it |
| Either of two streaming interfaces of an IAD wrong (protocol, class, MIDI, not there) | The other stands |
| `cx31993m` (emulated only) | Three adaptive alternates, volume on each channel, no mute |
| Every byte of a layout changed four ways | Parsed or refused, the walk's requests bounded |
| A 1.0 and a 2.0 function open at once | Each by its own layouts |
| The five Type I formats of 2.0; several named at once, for playback | Offered, the other four as 16-bit; the first that the layout can be |
| A capture alternate that names several formats | Not offered until the Audio Data Format control names one it can be; 16 answers, the refused, short, doubled and foreign ones leave it out |
| A limit, each side of it; each reason an alternate is not run | As `rdcuauli.h` has it |

The carried tests, after these changes: every program with each compiler, exit 0, no warning, the six recorded replays identical (read as blobs). Defects 5 and 7 are the level engine's own tests and the MIDI core's (task 7.9).

## The modules written here (task 7.8, record 0017, sections 9.5 to 9.10)

`rdcuauvn` (feedback and implicit feedback), 550,973 checks; `rdcuauvm` (volume corrections, capture writes, pacing), 79,083; `rdcuauv3` (USB Audio 3.0 and BADD), 10,813: each with MSVC 6.0 `/Od` and `/O2`, Open Watcom, and gcc with the address and undefined-behaviour sanitizers stopping at the first fault; exit 0, no warning but Open Watcom's W202 for functions of the shared headers `rdcuauvx.h` and `rdcuauwa.h` a program does not use, which `test-audio.ps1` excluded from the warning count for this reading. The Open Watcom leg now counts W202 as a build warning and fails if it occurs. The suite uses `-w3 -we` for Open Watcom and `/W4 /WX` for MSVC 6.0. It builds the host programs with each selected compiler and the altered copies with the first selected compiler, MSVC 6.0 `/Od` by default. A check is an assertion; most are made in loops over values.

| Vector | The modules |
|---|---|
| Feedback that never comes; that stops; that comes back unusable; a stack that holds everything; a stack that refuses | The stream ended, or played on and told of once, at 1 s and at 200 ms; not a loss by one clock alone; the last good rate kept |
| A value in another format: six rates, both speeds, 5 bits either way | Off, exactly the function without it; on, used from the third value; a conforming value never shifted |
| Implicit feedback, each condition of a pair alone; two that fit alike; another clock; the captured sets | Paired only when all hold, and not before the host asks; `sbx4`, `alc4080` and `cx31993m` have nothing to pair |
| 10 s of packets at 44.1 kHz, the device's clock at -1000, 0 and +1000 ppm | Each playback packet the count of a capture packet, in order; failed, part, short, long and hostile packets filled at the nominal cadence |
| The 23 rows of the volume corrections, both versions | As the rows; what comes out is a range the level engine takes; there and back for each value; no wrap over the widest range |
| A source chosen, refused, stuck, unreadable, held, fixed; both versions | Moved inner first, read back, put back; nothing sent or written where it must not be |
| A flood of level writes, 5 s, a value each millisecond to four units | Never two to a unit within 10 ms, one outstanding, every unit served, the last value sent; the same across the clock's wrap |
| A device that stops answering; rapid starts and stops; polls with nothing changed | Nothing more sent until an arrival; one SET_INTERFACE; none |
| A 3.0 function, and each BADD profile and size, in the model's layouts | Opened by its own entry alone; formats, paths, clocks and levels as 2.0's |
| Every byte of a 3.0 function and a profile changed seven ways, every cut, the storage filled to its last byte and past it | Opened or refused, nothing written past the storage, the requests bounded |
| A profile's control interface said twice, and nine times, more than the eight power domains held | Refused, one domain listed |
| A scaled device whose volume has two subranges, in amplitude and in dB; its range asked first, not asked, or asked after an answer of one subrange was kept | Its range, and its values set and read, passed as they are |
| Eight power domains, each said twice; nine | The eight listed once each; nine refused |
| A value of another size within a run and while a shift is in use, by value and by packet; a packet outside its bounds; an empty packet | Refused as one: the run begun again, eight in a row giving the shift up; the empty packet neither |

**Altered copies.** `test-audio.ps1 -Part mutants` with MSVC 6.0 `/Od`: 142 copies (`scripts/audio-mutants.ps1`), 142 caught. With the walk's five (branch `wt/lanea`, every part, `-Rebuild`, the WINUSB 1.4-pre copy and the usb-wdm-free clone named): 147 copies, 147 caught; every program with each compiler exit 0, no warning (52 runs); the codegen part 57 listings, no constant compare, the control found.

## The whole build

`scripts/build.ps1` with the serial core's suite and check beside this one's, on rdc-usb-core at the recorded commit `ff006f817e1d980ae860318822c56687e2487492` with its mirrors: 20 steps, passed, every test built again. In it the part on `usbaudio.c` is not run (no copy named); it was run by itself, 44 checks.

## Not read

No audio was played. No module has been linked into a driver. No controller, emulated or real, took part. USB Audio 3.0, BADD, implicit feedback and the detection of a feedback format have met no device and no model; the 3.0 vectors are one source's layouts, the specification not held. The pacing's figures have been read on no device, emulated or real. No volume correction has been read on the device it is for.
