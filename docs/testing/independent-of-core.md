# Independent of rdc-usb-core (record 0051)

Host-only; not visible in a guest.

## What was run

The host-suite run and its kit-complete rerun cover every `scripts/test-*.ps1` on this branch: 38 suites, each with a final exit of 0. The first runs of `test-audio`, `test-contract`, `test-uac1` and `test-video` lacked the NT 4.0 and Windows 2000 DDKs and the usb-wdm-free clone; those four were rerun with every required kit named. The supplied summaries are `suites-after.txt` and `suites-after2.txt`.

The five arrival checks ran with this repository's copied tools, including their self-tests, as recorded under "VALIDATION ACTUALLY RUN" in the implementation report. The text, list, import, kit, DriverVer and suite checks and their self-tests ran there too.

The six image builders used by `scripts/build.ps1` ran before the change, with rdc-usb-core at the commit then pinned, and after the change, with no rdc-usb-core reachable. The comparison is recorded in `image-compare.txt`; the INF sources are unchanged.

The isolated whole-build run, recorded in `build-after-fdx2.log`, used a checkout with no rdc-usb-core beside it, `RDCU_CORE` unset and compiler include variables cleared. Every host test was rebuilt.

## Results

### Host suites

These are the per-suite summary lines available in the two suite summaries, using the successful rerun where one exists. They are not totals across all compiler legs. Counts printed for an altered copy belong to that deliberately faulty copy, including its expected failures; they are not failures of the unaltered suite. Where no count was printed, none is inferred.

| Suite | Final exit | Recorded summary |
|---|---|---|
| `test-95port.ps1` | 0 | ow: exit 0, 281 checks, 0 failures; wdk71-amd64: exit 0, 281 checks, 0 failures |
| `test-aucore.ps1` | 0 | ow mutant engine-forget-keeps: caught, exit 1, rdcuautt: 262 checks, 1 failures; ow mutants: 38 of 38 caught |
| `test-audio.ps1` | 0 | codegen rdcuauto /O2: exit 1 (expected 1), FAULT rdcuauto: 72 of 72 responses not as written; NOT RUN: the vectors on WINUSB 1.4-pre's usbaudio.c (no copy named: -Winusb14Dir, RDCU_WINUSB14PRE) |
| `test-aues.ps1` | 0 | ow mutant gone-lost: caught, exit 1, rdcuautp: 238 checks, 1 failures; ow mutants: 37 of 37 caught |
| `test-aufe.ps1` | 0 | ow mutant wake-surprised: caught, exit 1, rdcuautf: 85 checks, 1 failures; ow mutants: 26 of 26 caught |
| `test-aufw.ps1` | 0 | audio front end glue's altered copies: 11 of 11 caught; w-ow: exit 0, rdcuaufw: 574 checks, 0 failures |
| `test-cardrd.ps1` | 0 | ow: exit 0, 113 checks, 0 failures; wdk71-amd64: exit 0, 113 checks, 0 failures |
| `test-cdrom.ps1` | 0 |    rdcucdtm: 657 checks, 0 failures; ow rdcucdtm: exit 0, 0 build warnings |
| `test-contract.ps1` | 0 | ow mutant sx-maxlength: caught, exit 1, rdcuclct: 1497 checks, 1 failures; ow mutants: 216 of 216 caught |
| `test-hcwdm.ps1` | 0 | layout-amd64: compile exit 0; altered headers: 2 of 2 refused by the layout check |
| `test-hid.ps1` | 0 |    rdcuhcst: 156 checks, 0 failures; ow-j rdcuhcst: exit 0, 0 build warnings |
| `test-hidmini.ps1` | 0 | wdk71-amd64 rdcuhmwt: exit 0, rdcuhmwt: 192 checks, 0 failures; wdk71-amd64 rdcuhdtm: exit 0, rdcuhdtm: 276 checks, 0 failures |
| `test-midi.ps1` | 0 | ow mutants: 104 of 104 caught; ow mutants in rdcumdtu: 28 of 28 caught |
| `test-msfe.ps1` | 0 | ow: exit 0, rdcumsft: 68 checks, 0 failures; wdk71-amd64: exit 0, rdcumsft: 68 checks, 0 failures |
| `test-msis.ps1` | 0 | ow: exit 0, rdcumsit: 410 checks, 0 failures; wdk71-amd64: exit 0, rdcumsit: 410 checks, 0 failures |
| `test-msnt.ps1` | 0 | altered copies: 54 of 54 caught; ow: exit 0, rdcumsnt: 2714 checks, 0 failures |
| `test-mswd.ps1` | 0 | ow: exit 0, rdcumswt: 1121 checks, 0 failures; wdk71-amd64: exit 0, rdcumswt: 1029 checks, 0 failures |
| `test-msxp.ps1` | 0 | mutant mu-scsi: caught; altered copies: 45 of 45 caught, 0 timed out |
| `test-ntport.ps1` | 0 | layout-amd64: compile exit 0; altered headers: 2 of 2 refused by the layout check |
| `test-pads.ps1` | 0 | mutant inf-360-pad-on-xp: caught, FAIL rdcupadx.inf [Models.NTx86] GIP: missing [] extra [USB\VID_045E&PID_028E]; altered INFs: 5 of 5 caught |
| `test-plat.ps1` | 0 | wdk71-amd64: exit 0, 32 checks, 0 failures; uses: 0 faults; altered uses: 9 of 9 caught |
| `test-printer.ps1` | 0 | ow mutant control-work-no-hold: caught, exit 1, rdcuprwt: 10877 checks, 1 failures; ow mutants of rdcuprwd.c: 36 of 36 caught |
| `test-prnmon.ps1` | 0 | ow mutant-07-mark-out-of-range: caught (port 0 and 65 marked); ow mutant-08-count-short: caught (the last port not counted) |
| `test-rtsx.ps1` | 0 | ow: exit 0, rdcurtst: 536 checks, 0 failures; wdk71-amd64: exit 0, rdcurtst: 536 checks, 0 failures |
| `test-scsicmd.ps1` | 0 | ow: exit 0, 99 checks, 0 failures; wdk71-amd64: exit 0, 99 checks, 0 failures |
| `test-serial.ps1` | 0 | wdk64 mutant suspend-quiet-kept: caught, rdcusrte exit 1, FAIL: 1600 checks, 2 failures; wdk64 mutants: 92 of 92 caught |
| `test-srnt.ps1` | 0 | ow rdcusrvt: exit 0, rdcusrvt: 2036 checks, 0 failures; ow rdcusrwt: exit 0, rdcusrwt: 2272 checks, 0 failures |
| `test-testcache.ps1` | 0 | ok: a reuse check that throws on a stamp it cannot read lets the image's lock go; test-testcache: 49 cases, 0 failed |
| `test-tnet.ps1` | 0 | ow: exit 0, 107 checks, 0 failures; wdk71-amd64: exit 0, 107 checks, 0 failures |
| `test-uac1.ps1` | 0 | mutant feedback-scale (a 10.14 feedback value not scaled to 16.16): caught, FAIL line 217: UacRateFeedbackPacket(&rate, raw, 3, 0, 3, 3) == UAC_FEEDBACK_VALUE; mutants: 9 of 9 caught |
| `test-uas.ps1` | 0 | ow mutant barrier-phase: caught, exit 1, 183 checks, 1 failures; ow mutants: 29 of 29 caught |
| `test-uasfe.ps1` | 0 | wdk71-amd64 rdcuaswt: exit 0, rdcuaswt: 4418 checks, 0 failures; wdk71-amd64 rdcuastb: exit 0, rdcuastb: 81 checks, 0 failures |
| `test-urbad.ps1` | 0 | b-wdk71-amd64: exit 0, rdcumsbw: 642 checks, 0 failures; w-wdk71-amd64: exit 0, rdcumdwt: 558 checks, 0 failures |
| `test-video.ps1` | 0 | compile leg wdk71 rdcuvdco: ok; compile leg wdk71 rdcuvdfm: ok |
| `test-videofe.ps1` | 0 | ow mutant m420-not-dispatched: caught, exit 1, rdcuvdtf: 96 checks, 1 failures; ow mutants: 28 of 28 caught |
| `test-videofl.ps1` | 0 | ow altered copy retired-still-found: caught, exit 255, assertion failed; ow mutants: 25 of 25 caught |
| `test-videopc.ps1` | 0 | ow mutant call-core-first-selector: caught, exit 1, rdcuvdtp: 154 checks, 25 failures; ow mutants: 42 of 42 caught |
| `test-videosm.ps1` | 0 | ow mutant mismatch-not-detected: caught, exit 1, rdcuvdtw: 547 checks, 15 failures; ow mutants: 56 of 56 caught |

The audio rerun's exit 1 for `rdcuauto /O2` is the expected code-generation probe result: 72 of 72 responses not as written. Its summary explicitly leaves the optional vectors on WINUSB 1.4-pre's `usbaudio.c` unrun because no copy was named. The video summary reports successful WDK 7.1 compile legs for `rdcuvdco` and `rdcuvdfm`, without a check count.

### Arrival checks

All five checks and their self-tests exited 0. Each comparison below reported 0 differences; each range check and self-test reported 0 failures.

| Check | Recorded comparison counts |
|---|---|
| Storage | 3 files, 20257 code tokens, 0 script lines, 0 permitted regions; exact comparison: 3 files, 3160 lines; source part: 4 files, 114 ranges, 321 edits |
| HID | HID map: 4 files, 17 ranges, 195 edits; precision touchpad map: 1 file, 2 ranges, 57 edits |
| UAS | 12 files, 69687 code tokens, 0 script lines, 0 permitted regions; exact comparison: 12 files, 12635 lines, 10 comment lines rewritten as listed; source part: 4 files, 88 ranges, 64 edits |
| CD and DVD | 1 file, 19 ranges, 56 edits |
| Serial | Candidate: 19 files, 11458 lines, 22 lines rewritten as listed; candidate tokens: 13 C files; source part: 6 files, 62 ranges, 78 edits; test source part: 1 file, 3 ranges, 9 edits; correspondence map: 3 files, 161 functions |

The copied tools' self-tests reported `strip_compare`: 96 checks, 0 failures; `apply_renames`: 39 checks, 0 failures; `ranges.py`: 0 failures. The storage, HID, UAS (including its engine map), CD and DVD, and serial wrapper self-tests each reported 0 failures without a check count.

### Repository checks

These are the implementation report's readings, before this document was filled. Every check and self-test exited 0.

| Check | Recorded result | Self-test |
|---|---|---|
| check-text | 1061 files, all ASCII with CRLF | 10 cases, 0 failures |
| check-lists | 57 ticked tasks, every summary sentence agrees; each task number occurs once across the two roadmaps | 52 cases |
| check-imports | No WDM binary present; nothing to check, so this run is not image import validation | 14 cases, 0 failures |
| check-kits | 53 scripts read the kits, each with its tools fallback | Passed; no count printed |
| check-driverver | 20 tracked INFs with the DriverVer placeholder | Passed; no count printed |
| check-suites | 38 scripts, 0 reasoned exceptions; every suite is a build step | 37 cases, no failures |

### Driver images

All 12 compared files agree: 10 `.sys` files are equal after zeroing only the PE header `TimeDateStamp` and `CheckSum` and the export or resource directory `TimeDateStamp`; the two `.pdr` files are byte-for-byte identical. The comparison reports 0 differing images. INF sources are unchanged.

| Builder | Compared files |
|---|---|
| hidclass | x86 `hidclass.sys` (export directory timestamp normalised) |
| hidmini | x86 `rdcuhdu.sys` |
| msfe | x86 and amd64 `rdcumsc.sys`; x86 `rdcumsio.pdr` |
| pads | x86 and amd64 `rdcupad.sys` (resource directory timestamps normalised) |
| srfe | x86 and amd64 `rdcuser.sys` |
| uasfe | x86 and amd64 `rdcuas.sys`; x86 `rdcuasio.pdr` |

### Isolated whole build and limits

Steps 1 to 73 of 76 passed, including every host suite, the arrival checks and the six driver image builders. Step 74, the rig programs `rdcuhit.exe` and `rdcuh16.com`, stopped because NASM was absent from that checkout's kit folder: a setup gap. Steps 75 and 76 were not reached. This is not a completed whole build.

Rerun with NASM: the whole build from the isolated checkout passed, 76 of 76 steps.

The optional Own body of RDCUMSBV.VXD moved to rdc-usb-windows (its record 0085).

Two earlier runs stopped on faults outside this change. One hit the MSVC 6.0 compiler fault C1900 in an altered copy of the serial suite, the fault of roadmap task 0.15. Another counted a W202 warning in `test-audio` as a fault only when the checkout's path was long: the suite's warning filter reads a compiler line that the console wraps. The same suite passes from a shorter path. Neither fault touches a file this change edits.

All these readings are on the build host. No guest has read this change.
