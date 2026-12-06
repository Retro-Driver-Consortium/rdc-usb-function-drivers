# 0099 - The build runs independent steps at the same time

**Status:** Accepted under the maintainers' blanket agreement for records that pass an independent review (maintainers: "Existing and future"; `AGENTS.md`, "Agreement under a blanket decision").
Requested by the maintainers: a whole build takes about forty minutes, and its
steps are independent enough that most of that time can overlap. The change is
to `scripts/build.ps1` (`-Jobs N`) and its scheduler `scripts/stepsched.ps1`;
`-Jobs 1` is the build as it was.

## 1. What was seen

`scripts/build.ps1` runs its steps one after another: the checks, 47 host
suites (each built and run with MSVC 6.0 and Open Watcom 2, many with altered
copies, every compiled test built again), the arrival checks and the driver
image builds. A whole build took about 2300 seconds on this machine, most of
it in the host suites, each of which uses a few of the processors only (its
altered copies run on up to four workers, `scripts/altpar.ps1`).

## 2. The audit

Every step's script was read for what it writes (output folders, object and
image names, temporary files, cache stamps and locks), what it reads that
another step writes, and what order the build itself needs.

| What | Finding | Consequence |
|---|---|---|
| Output folders | Every host suite and image builder writes under a folder of its own (`out\<name>-test`, `out\<name>-wdm`, `out\images-work\<name>`). The three suites that start another suite give it a subfolder (`test-msfe.ps1` runs `test-mswd.ps1` in `out\msfe-test\wdm`, `test-uas.ps1` runs `test-uasfe.ps1` in `out\uas-test\mapper`, `test-msnt.ps1` runs `test-msnl.ps1` in `out\msnt-test\msnl`). | none to share |
| Test cache stamps and locks | One stamp and one lock beside each image (`testcache.ps1`); `RDCU_REBUILD=1` builds every test again. | none to share |
| `TMP` and `TEMP` | One folder for the whole build today; the compiler fault under load recorded in `docs/build-and-test.md` came from a shared one. | each step gets its own |
| Temporary folders of checks | `check-text`, `check-imports`, `check-driverver`, `check-lists`, `check-suites`, `test-testcache`, `test-hostrun`, `test-vxd-link`, `test-check-settings` and `check-msnl-kernels` use names with a new GUID or `mkdtemp`. | none to share |
| Open Watcom's working folder | `wcl386` writes its linker directives (`__wcl__.lnk`) in its working folder, and `Invoke-HostTestWcl` ran it in the caller's. Two suites at once share that folder, and the text check lists untracked files that are not ignored. | `Invoke-HostTestWcl` runs it in the image's own folder |
| `test-hostrun.ps1` | Looks for `PING.EXE` started with `-n 1xx`; no other step starts `ping`. | none |
| Git | The text check, the lists check and the arrival checks read (`ls-files`, `cat-file`, `show`). `build-msfe.ps1` runs `git status` only for a boot receipt, which the build does not ask for. | the steps get `GIT_OPTIONAL_LOCKS=0` |
| Bytecode | Every Python step runs with `-B`. | no writes in the tree |
| `out\arrival` | `candidate_history.simulator_file` writes the camera simulator file there; the camera viewer rig's self-test is the one step of the build that reaches it, and it replaces the file by an atomic rename. | none |
| Kit folders | No step of the build runs a kit's `setenv.bat` or anything else that writes inside a kit folder (the compilers and kits are only read; the Windows 98 DDK's headers are copied out to a step's own folder; `test-testcache.ps1` writes in a stand-in kit it makes in its own temporary folder). | none |
| `out\test\uac1` | `build-test.ps1` is not a step of `build.ps1`; its work folder of junctions is its own, and a folder a stopped run left is removed by the next run. | none |
| `out\bin` | `check-imports.ps1` as a step scans `out\bin`, which a build does not fill; each image builder runs the same script on its own images, inside its step. | none |
| The source tree | Suites, builders and altered copies write under `out\` (ignored by Git) and create no untracked file elsewhere. | none |

Order the build itself needs: the setup check removes `out\images-work` and
checks what the build needs, so it is first; the two image version checks read
the storage and UAS image folders; collecting the images reads every image
folder and the rig programs' `SOURCE.txt`; the staged DriverVer check reads
`out\images` after the collection. These five steps are serial. The scheduler self-test is also serial so
its fixture workers can use the full allowance with no other workers running.

## 3. The change

`build.ps1 -Jobs N` (6 by default; 1 is the build as it was, one step after
another in the process, with no scheduler and no extra files). Each step is
serial (it waits for every step before it and every step after it waits for it)
or parallel (it waits for the last serial step before it). A step is parallel
only when its exact name is on the list in `scripts/stepsched.ps1`; every other
name is serial, whatever it begins with, so a step added to the build runs as
before until it has been audited and listed. `test-stepsched.ps1` fails when a
listed name is not a step of the build.

A parallel build starts each parallel step as `build.ps1 -RunStep n -StepLog <file>`.
The scheduler creates the process suspended with its job object in the
Windows job-list attribute, then resumes it. The scheduler creates and
assigns the suspended worker separately only on hosts older than Windows 10
(as reported by `RtlGetVersion`) or when attribute sizing, initialization or
update returns `ERROR_NOT_SUPPORTED`. On Windows 10 or later, other attribute
errors, including `ERROR_INVALID_PARAMETER`, and any error from extended
process creation stop the build before a worker starts. Killing the scheduler
between creation and assignment can leave a suspended worker on the fallback path.
`RdcuJob.LastLaunchMode` records `joblist` or `assign`.
A suspended process whose assignment or resume
fails is terminated and waited for. If that termination cannot be confirmed,
the diagnostic includes the original assignment or resume error. The job ends
its processes when its last handle closes. The step has ended when its process
and its descendants have exited. Descendants still running after ten seconds
are terminated.
On every way out, the scheduler keeps each acquired job through termination
and accounting, and closes every process and job handle. If termination or
accounting fails, the build exits 1 and reports where it kept the scheduler
files, even after every step passed.

The worker gets the caller's PowerShell working folder, its own `TMP` and
`TEMP` from its first instruction, and `GIT_OPTIONAL_LOCKS=0`. After applying
defaults, the build makes `WdmFreeDir`, `WinWdmDir` and `TextRoot` absolute
once, before exporting the environment or constructing the step table.
Setup, serial steps and workers use the same paths. Relative paths
are resolved against the caller's PowerShell location. A root-relative path
uses its current drive and a drive-relative path uses the named drive's
remembered location, including a bare drive name. Standalone host suites
that use Watcom resolve `-Out` against the caller's PowerShell filesystem
location before constructing paths. The scheduler passes arguments directly
to the worker with C runtime quoting. The rig program steps pass their script, kit and output paths through `RDCU_RIG_SCRIPT`,
`RDCU_RIG_VC`, `RDCU_RIG_OUT` and, for the input rig, `RDCU_RIG_NASM` for
that invocation. This keeps percent signs literal. The batch files also
accept positional arguments when run by hand.

The worker writes PowerShell records and direct console output to one shared
stdout and stderr capture in UTF-8 without a BOM.
The worker's console uses code page 65001 and sets `PYTHONIOENCODING=utf-8`
and `PYTHONUTF8=1` for Python children. PowerShell decodes piped native
output as UTF-8 in a worker. Other tools can emit text in an ANSI or OEM code page.
For example, OEM bytes copied by `cmd.exe type` display as their original
characters in a serial build using that OEM page, but invalid UTF-8 bytes
display as replacement characters in a worker. The comparison used saved ASCII logs. The corresponding steps had the same pass or fail results, with the diagnostic differences listed in the testing note. UTF-8 mode also makes UTF-8 the default encoding of files and text pipes a Python child opens without naming one; the build's Python names its encodings or reads ASCII, so its steps read the same in both modes.
The scheduler replays it
once in the order written, treating LF and CR LF as line endings, preserving
a bare CR and blank lines, and adding a host line break to a final unterminated
line. The build prints each step's complete output in step order under its
usual header. Serial steps use the build's own host, including its native
stream handling. The first failed step in step order ends the run. A parallel
step's uncaught error is recorded beside the capture in `.err` and rethrown
after its output as the error's text and position, with exit 1.

The audio builder creates a work folder with an owner process ID and start
time. A later run removes an abandoned folder only after checking that its
root is an ordinary directory and its readable, complete owner record
identifies an exited process. Cleanup unlinks only the known junctions
(`checkout`, `ddk`, `msvc`) and deletes only `owner.txt` and `uacwdm.obj`.
Unknown entries leave the folder in place and are reported. A creation
failure rolls back the entries made in that attempt.

`-StepTimes <file>` writes each finished step's seconds and exit code in
parallel runs. `-ShowPlan` prints the plan. `-StepsFile` supplies fixtures for
`test-stepsched.ps1` and puts the build scratch beside the fixture file.

## 4. What stays as it was

The step list and the order of the log, each step's script and its checks, the
warnings checks, `RDCU_REBUILD=1` (the build sets it for every step), the
images and their manifest, and the exit code. `-AlterJobs` is separate: the
altered copies of a suite still run on their own workers inside the step.

## 5. Verification

`scripts/test-stepsched.ps1` runs as a serial barrier with `-Workers` set to
the build's own `-Jobs`. It measures the combined fixture worker peak and
checks the stop and killed-host fixtures against their granted allowance.
The cases exercise ordered output and serial barriers, the first failing
step, process and job cleanup on injected launch, assignment, resume,
termination and accounting failures, and a real fixture build that exits 1
after a passing step when teardown fails. Combined launch and accounting
failures and combined resume and suspended-process termination failures must
report both errors. Job-list fault cases verify that unsupported attribute
calls allow separate assignment, while invalid or denied calls and failures
from extended process creation stop without creating a worker. A fixture kills
the scheduler before resume on the job-list path and checks that the worker
exits. The forced fallback reports its launch mode before assignment, where the
test cleans up the suspended worker explicitly. Output cases cover mixed streams and
line endings, UTF-8 Python and PowerShell children, and OEM bytes from cmd.exe.
Path cases use relative, root-relative and drive-relative paths, the remembered
location on another drive in both the setup Git call and a fixture worker,
a standalone Watcom CD/DVD test with relative `-Out`, a rig checkout with percent
signs, and Git clone paths ending in a backslash or plus sign. The audio builder
fixtures cover
live and stale owners, junction roots, unknown entries, incomplete or unreadable
markers and rollback when a junction cannot be created. The real build's plan
checks the serial barrier and the parallel step list.

The saved comparison of a whole build with `-Jobs` at its default against a
whole build one step after another is in
`docs/testing/parallel-build-steps.md`.
