# The host suites' altered copies on several workers

A test note (light process: build and check scripts only). What `scripts/altpar.ps1` changes is the time a host suite takes; what it must not change is any line a suite prints, any copy's verdict, or a suite's exit code. Host-only; not visible in a guest.

## What was run

- **This repository:** branch `wt/paralter`, the commit that adds this note's scripts; rdc-usb-core at the commit `scripts/core.commit` names.
- **Compilers:** MSVC 6.0 and Open Watcom 2, from `tools\`, on the build host (32 logical processors, so the default is 4 workers). `RDCU_REBUILD=1`, as the build sets: every test and every copy built again.
- **Each suite twice on the same tree, in the same folders:** first with `-AlterJobs 1` (one copy after another, the path the suites took before), then with `-AlterJobs 4`, each run's whole output kept.
- **The comparison:** every line that gives a copy's verdict (it names `caught`, `NOT CAUGHT`, `BUILD FAILED`, a fragment not found or a time-out), and then the whole output, line by line.

## Results

| Suite | Altered copies (both compilers) | One after another | 4 workers | Verdict lines the same | Whole output the same | Exit |
|---|---|---|---|---|---|---|
| `test-adapt.ps1` | 468 | 414 s | 154 s | 470 of 470 | 486 of 486 lines | 0 and 0 |
| `test-contract.ps1` | 408 | 398 s | 160 s | 416 of 416 | 447 of 447 lines | 0 and 0 |
| `test-uas.ps1` | 262 | 394 s | 138 s | 266 of 266 | 288 of 288 lines | 0 and 0 |
| `test-midi.ps1` | 208, 56 of them run again in `rdcumdtu` | 364 s | 134 s | 268 of 268 | 280 of 280 lines | 0 and 0 |
| `test-scsicmd.ps1` | 63 | 9 s | 4 s | the summary line | 6 of 6 lines | 0 and 0 |

The verdict lines include each compiler's summary lines (`mutants: N of N caught`) and, for `test-contract.ps1`, the header checks' planted clashes, which run one after another both ways. The times are wall times of the whole script, its unaltered tests included, single runs, measured on a shared build host whose other work was not held still; each newly built program is also a new file to the host's scanner. They are not a benchmark.

## The whole build on 4 workers

`scripts/build.ps1` with no `-AlterJobs` (so 4 workers each), on the tree of `wt/batch19` with this change: steps 1 to 23 passed, steps 8 to 23 (the host suites up to `uac1`) in 1,147 s. Step 24 (`test-audio.ps1`) caught its 179 altered copies of 179 and then failed in its `codegen` part, which does not run altered copies: `src/class/audio/rdcuaucl.c`, the audio core's class table, is compiled there with no path to the contract's headers. The same script without this change fails the same way (`-Part codegen`, three listings not built), so this is the tree's failure and not this change's; its fix is not part of this change. The remaining host suites (steps 25 to 43) were then run one after another, each as the build runs it, on 4 workers each: every one exited 0, every altered copy caught, in 1,241 s.

| Step | Suite | Time on 4 workers |
|---|---|---|
| 8 | storage | 19 s |
| 9 | HID | 60 s |
| 10 | UAS | 117 s |
| 11 | contract | 158 s |
| 12 | adapter | 142 s |
| 13 | the adapter on the contract | 189 s |
| 14 | the class glues on the contract | 86 s |
| 15 | the URB adapter's pure part | 25 s |
| 16 | CD and DVD | 2 s |
| 17 | MIDI | 160 s |
| 18 | video | 74 s |
| 19 to 23 | the webcam's four suites, `uac1` | 115 s |
| 24 | audio (179 altered copies, then the failure above) | 136 s |
| 25 to 26 | the audio stream engine, the audio core's class table | 101 s |
| 27 | serial (with its `wdk64` leg; one copy, `run-beside-run`, caught by its time bound on each compiler) | 600 s |
| 28 to 38 | the platform answer to the HID minidriver, 11 suites | 164 s |
| 39 | the UAS WDM front end | 55 s |
| 40 to 41 | game pads, the serial front end and NT side | 32 s |
| 42 | printers | 285 s |
| 43 | the printer port monitor's part | 4 s |

## A suite with a time bound, both ways

`test-serial.ps1` bounds each copy's run at 60 s or ten times the unaltered run with its build, whichever is longer, and counts a copy that outlives it as caught. Its 276 copies (MSVC 6.0, Open Watcom 2 and the `wdk64` leg) were run the same two ways: 1,819 s one after another, 659 s on 4 workers, both exit 0, every copy caught. The two outputs differ in two lines of 336, and in nothing but a number: the bound that `run-beside-run` outlived, on MSVC 6.0 (106 s one after another, 103 s on 4 workers) and on the `wdk64` leg (140 s and 132 s). The bound is measured from the unaltered run at each run, so it differs between any two runs; the verdict, caught by the bound, is the same.

## After the review's changes

The review of the first version asked for at most N copies to run at once with no copy started after one that failed, the copies' programs stopped when a run ends early, a relative output folder made full, and the pool's setup inside its cleanup; then a loaded run of `test-serial.ps1` on 4 workers caught one copy (`gone-twice`, on the `wdk64` leg) by an empty exit code instead of by its failed check, where the run one after another had caught it by `rdcusrte`'s failed checks: `Start-Process` had lost the program's exit code. So the five suites that bound a program's run now start it with `Start-AltParProgram` (`docs/build-and-test.md`). A check of those changes then asked for the finished copies to be taken in before any is started (so that none starts after a failure already ended), at most 63 at once, the programs stopped in up to three sweeps, each only while it is the process found (its start time to the millisecond) and waited for, with a warning for any left, the pipelines' stop bounded (one not stopped within 30 s left, with the pool, to the end of the process, and said), and the programs' output copied as bytes. With the version that does all this, on the same tree, the build host more loaded than for the first runs (other lanes' builds), each suite compared with the first run one after another:

| Suite | One after another | 4 workers | Compared with the first run one after another |
|---|---|---|---|
| `test-scsicmd.ps1` | (the first run, 9 s) | 9 s | the whole output the same |
| `test-adapt.ps1` | (the first run, 414 s) | 217 s | the whole output the same |
| `test-contract.ps1` | (the first run, 398 s) | 244 s | the whole output the same |
| `test-midi.ps1` | (the first run, 364 s) | 212 s | the whole output the same |
| `test-uas.ps1` | 514 s | 229 s | the whole output the same, both ways |
| `test-serial.ps1` | 2,010 s | 744 s | every verdict the same, each copy caught by the same test; the outputs differ only in the bound `run-beside-run` outlived, on each of the three compilers |
| `test-ctadapt.ps1` | not run | 292 s | exit 0, 108 of 108 copies caught |
| `test-ctglue.ps1` | not run | 159 s | exit 0, 62 of 62 copies caught |
| `test-hidmini.ps1` | not run | 70 s | exit 0, 36 of 36 copies caught |

A stand-in body outside the suites held the stop: eight copies on 4 workers, the second throwing at once while the others each wait on a program running two minutes; the first copy's run ended and its lines were written, then the second's error ended the run; the two copies started after it were stopped with their programs (none left running), and the last four were never started.

## What this does not show

- A copy that is not caught, or whose build fails, was not among these runs (every copy was caught both ways); that path is the same code as a caught copy's and is held only by reading.
- A copy that throws was tried on a stand-in body outside the suites (above), not in a suite. A Ctrl+C was not tried.
- A copy whose run is bounded shares the processors with the others: a bound close to a copy's own time is closer with several workers (`docs/build-and-test.md`, "Altered copies on several workers").
