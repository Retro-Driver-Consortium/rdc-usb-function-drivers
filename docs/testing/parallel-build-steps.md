# A whole build with the steps at the same time

A test note (build scripts only; design record [0099](../design/0099-parallel-build-steps.md)). What `build.ps1 -Jobs N` changes is the time of a whole build; what it must not change is any step, any step's pass line, or any image.

## What was run

- **The tested snapshot:** commit `04b7c102d77a62ceb8499ac9b83212f0cecab1e3`, recorded in the run's worktree file. The proof runner requires a clean worktree. Later commits change only this note. Earlier clean runs at `d9d7f282`, `0db6c72d` and `8b03a6bd` also passed with the same step list, image names, sizes and INFs. Those runs predate the final scheduler changes.
- **Whole builds, `RDCU_REBUILD=1`, the release environment** (kits outside the repository, the usb-wdm-free clone and an rdc-winwdm checkout named by environment variables), on the build host (32 logical processors), in a tree of its own with a private `TMP`; other work was running on the machine during this run (the processors were 60 to 85 percent busy at the times they were read), which stretched the longest suites.
- **Steps at the same time:** the snapshot, `-Jobs` at its default (6), 98 steps (the 97 of the build one step after another and this change's `self-test of the step scheduler`). The seconds of each step are in the file `-StepTimes` writes.
- **One step after another:** the saved serial baseline, commit `f82bb173a97cbc3c8ad133a3ba224099fa8cf8e5`, ran 97 steps in 2290 s. Another serial run took 3175 s while other work kept about two thirds of the processors busy.
- **The comparison:** the list of step names; every other line of the logs, with the numbers of the steps, the trees' paths, scratch folder names and the times a line states taken out; the images' manifest (names, sizes, sets, SHA-256).
- **The audio builder, apart** (`scripts/build-test.ps1` is not a step of `build.ps1`), at the same snapshot: one run to the end, and one run ended with its work folder in place.

## Results

- **The build passed:** 98 steps, `BUILD OK`, no compiler or linker warning, all 98 step rows exit 0, in 6482 s on the loaded machine. That figure is not a speed measurement: the same machine took 1154 s for `d9d7f282` when it was otherwise idle, 1926 s for `0db6c72d` and 3765 s for `8b03a6bd` with other builds and readings running, and the longest suites (the UAS WDM front end 972 s, the storage upper side to the I/O Supervisor 951 s, the printers 723 s) were slowed several times over. Compare time only between runs on an idle machine.
- **The step list** is that of the build one step after another, in the same order, with the self-test of the scheduler added.
- **The logs** differ in the tree's path, the scratch folder's name (each step's own, below the build's), counts of a step that counts its own files (the text check counts more files, the suites check one more script), a few counts that depend on a time bound (the printer suite's checks in some altered copies), the times, and the lines of the new self-test. Both runs caught every altered copy. The MSVC 6.0 printer case `cancel-lock-kept` failed with `a gate never opened` in the serial baseline and `a spin lock never let go` in the parallel run. Two more lines differ in the logs: the webcam request-policy `calls-out` copy names a symbol with another ordinal (`02B` before, `02A` here), and the WDK x64 serial `run-beside-run` copy, which timed out in one run, ended with exit 1 and three failed checks in the other; both copies were caught in both runs.
- **The images:** 25 files with matching names, sizes and sets. All nine INF hashes matched. Among the other files, both PDRs (`rdcuasio.pdr` and `rdcumsio.pdr`) and `rdcuh16.com` matched, and 13 hashes differed. The saved manifests establish which hashes differ. The runs did not isolate the causes of the differences.
- **Open Watcom:** no clash between the host suites that run the compiler side by side.
- **The audio builder:** a run to the end exited 0, built `rdcuuac1.sys` and left no work folder. A run whose process was ended while the compiler was running left its work folder with the three junctions; the folders they name (the checkout, the Windows 2000 DDK, MSVC 6.0) were untouched; the next run in that output folder removed the stale folder, exited 0 and built the driver, and the kits and the checkout were still whole. The builder has since stopped making a work folder and junctions (record 0099), so this reading and the one above describe that snapshot only.
- **Earlier runs of this change** failed in the scheduler's self-test (a cleanup waited for too short a time on a loaded machine; a case that ran with the wrong worker allowance); they are fixed in the snapshot above and are not counted.

## Limits

The time depends on the machine: the processors left over from other work, and the longest suite, which no number of processes shortens. `-Jobs` above 6 was not run.
