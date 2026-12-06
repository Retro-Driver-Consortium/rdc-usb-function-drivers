# Deferred UAS disk I/O on the build host

Design record [0089](../design/0089-uas-own-ios-async-data-path.md)
describes the earlier Windows 98 SE emulator stalls. This record
covers the new route's build-host readings.

## Earlier Windows 98 SE emulator readings

The StoreJet load used an emulated UAS disk on xHCI. The first five
runs show that the IOS calldown could still accept a piece while the
workers failed to dequeue it. This motivated moving both submission
and completion of disk pieces to the calldown DPC.

Each run ID names an existing evidence directory. The archive hash
is for its evidence.zip. The image hash is the x86 rdcuas.sys listed
in result.json under USBDRV/uas/98-me.

| Evidence directory | Change under test and observed result | Evidence archive SHA-256 | UAS image SHA-256 |
|---|---|---|---|
| uasbsod-frz11.uasbsod.sj-load | Timed event wait. Worker stall and Disk Write Error. | 29122d8efbc9375673fffcd9f10cfc0d1e831b24af3aa976adc58fc2299eef3e | 4aea0dee90d99394794eee27335e6db7a0ce6109d69e18b945fdc6e64ef70f4c |
| uasbsod-frz12.uasbsod.sj-load | VMM delay polling. Worker stall and Disk Write Error. | 925a989d6299bf63a7c607fe79763cb71d31a465a64bfc8cd1f5d0754410d042 | 2c7175081feb078bdc6a0d9b3bdce95043f9a6274aabf11494d1fda1875da8bd |
| uasbsod-frz21.uasbsod.sj-load | Delay polling and worker answers from the IOS DPC. Unsent IOP timed out, then Disk Write Error. | c2a77c74439632fd921ee5e411fb9709a5e89dd87dab5faf56967b80b01a5de6 | d0304986c46ecc290dba5b497f9af6f4684faf5fbedecf3ec23239661c65a09f |
| uasbsod-frz30.uasbsod.sj-load | Delay polling and worker priority 16. Worker stall and Disk Write Error. | 2194b37b93e0b55e83d1d357a22613bf2a03046e28e0ca5ef36c2dc8b671330f | c71224bf929e0c04143dd34a485bab5436896bca24f33dc22d4ac7b59b912aeb |
| uasbsod-frz40.uasbsod.sj-load | Wake event signals omitted. Unsent IOP timed out, then Disk Write Error. | 49638aaf1f4547670ed292d1068de5d8718ecac37c64f4bbbf90890947ea1471 | 7212a93bb457187cbf9204800bec28a02086a6bf19dad3395484cc2c5349d8ec |
| uasbsod-frz50.uasbsod.sj-load | Diagnostic async build. Two buffered and two unbuffered passes completed with zero errors and zero verification errors. The third run started and the host limit expired with the helper still active. | 724e34380ad80d3b45bb54e77161dd0ff26401cc77e11738cd6ff2e398d38592 | 28ac6cdcaa717c15a0d2dd5ae601ec9d1a7119b27ef8ddc9cbb74a3f53ad8f6e |

The frz50 image also carried diagnostic logging, the executor HUNG
watchdog and VMM polling. The product images were exercised on the
build host only.

## Product build-host readings

The fake IOS exercised the real calldown and watchdog with a
worker that never ran. A write spanning three pieces reached the
deferred transport, completed one piece at a time, and held the
following flush through the write's IOS callback. The watchdog
answered an expired write while its private block was still held.
Late engine completion returned the block without answering IOS
again. Surprise removal answered once with NO_DEVICE and retained
the private block until the engine returned. A refused submission
answered with NO_DEVICE and did not fence the unit. BUSY used the
side timer, preserved the write bytes, and issued a later attempt
within the original IOP budget.

The UAS transport test checked deferred submit without entering
the fake host's wait, the separate DMA bounce and request timing,
and NEVER_STARTED and HANDBACK on refusal. An expired read left
the caller's bytes alone. A KEPT answer retained the private DMA
allocation. The unit core test placed a worker flush behind a
deferred write and its fallback REQUEST SENSE. The flush stayed
queued until the deferred piece released ownership. The front-end
test enabled the route on VMM with NTKERN and exercised the
existing worker binding on WINWDM. The engine test drained an
active async write, withdrew an unsent one with no-start proof,
and refused async admission during suspend. An ordinary queued
request survived the same suspend and completed after resume.

The altered copies route disk pieces back through the worker at
the side and at the unit-core entry, move the async retry back
through the blocking pause, keep an unsent async piece across
the power hold, and accept async submissions during suspend.

The ordinary and LogE9 builds produced x86 and amd64 UAS and
storage images. The x86 images passed both Windows 98 export
floors, the amd64 images passed their allowlists, the storage
allowlist matched the WINWDM export surface, and the PDRs passed
their LE checks. The product executor uses the timed multi-object wait.
The storage allowlist contains 61 x86 imports.

| Host suite | Runs | Checks | Altered copies caught |
|---|---:|---:|---:|
| test-uas | 28 | 87250 | 505 of 505 |
| test-uasfe | 20 | 73564 | 320 of 320 |
| test-msis | 5 | 6963 | 210 of 210 |
| test-msxp | 10 | 2094 | 67 of 67 |
| test-urbad | 18 | 14683 | 265 of 265 |

The text and list checks passed. The UAS INF check passed 195
checks and caught 48 altered copies.

The build output contains a SHA256SUMS manifest for all twelve
images. Its SHA-256 is "10d6ebca213d61c6fba99c641e3f33f70696293d87ddcb078a3bb94ce26c9ae1".

## Bounded deferred turns on the build host

Fake IOS queued twenty IOPs and observed calldown batches of eight,
eight and four. A write with ten inline-completing pieces sent four
pieces in the first eight-action turn and completed once after
continuing. A stalled worker gate kept a SEND on the 10 ms timer.
At expiry the watchdog answered twenty IOPs over three batches,
left the write unfenced, and returned the private block without
submitting it. A publication at the last timer-programming unlock
raised a calldown kick with the timer disarmed. A subsequent fake
turn consumed that publication. The WDM relay and continuation
timer were built for x86. Their scheduling on NTKERN remains to be
read.

A stopped IOP callback submitted a follower on every answer for
nineteen IOPs. The fake measured callback depth one. It saw a
continuation after the first eight replies and one NO_DEVICE answer
for each IOP. The removal tests also covered an IOP already in the
core and one published before the stop.

The unit fake placed two sibling-LUN flushes and a due media poll
behind a deferred write and its fallback sense. The waiting worker
ran one flush and the poll before the next async piece. A
reservation left unclaimed blocked admission at 29 ms and admitted
it at 30 ms. During a delayed LUN 1 INQUIRY with LUN 0 already
published, LUN 0's async write received BUSY. Both probes completed
and the write obtained admission after attach.

The bridge fake failed only its private allocation and observed a
resource result with no-start and handback, without engine submit.
The fake IOS exhausted the retry ladder for both allocation
pressure and no-start BUSY, reporting MEMORY_ERROR and TIME_OUT
respectively. Neither path fenced the unit. The engine withdrew an
unsent write during suspend and during an explicit dispatch hold,
and accepted a write after reopening admission. The bridge
classified the unsent withdrawal as BUSY and preserved the
posted, uncertain abort. The fake front end forwarded an NTKERN
query-remove and its cancellation with admission open.

The remaining readings include IOS buffer and scatter-list
residency, callback stack margin, actual NTKERN DPC and timer
latency, and responsiveness under sustained I/O. A worker stalled
inside an admitted pass still owns the instance. The build-host
reading establishes the IOP timeout behavior while that ownership
persists. No guest or emulator ran for this change.

| Host suite | Runs | Checks | Altered copies caught |
|---|---:|---:|---:|
| test-uas | 28 | 87387 | 507 of 507 |
| test-uasfe | 20 | 73585 | 320 of 320 |
| test-msis | 5 | 8948 | 219 of 219 |
| test-msxp | 10 | 2164 | 75 of 75 |
| test-urbad | 18 | 14683 | 265 of 265 |

The text and list checks passed. The UAS INF check passed 195
checks and caught 48 of 48 altered copies. Ordinary and LogE9
builds produced x86 and amd64 driver images and both x86 port
drivers. All eight driver images passed the import checks. The
x86 images passed both Windows 98 export floors and both storage
builds also passed the 61-import WINWDM check. The four port
driver images passed the LE checks.

SHA256SUMS covers all twelve binaries and has SHA-256
`01953c1128f22e565bd5d18ff6cca2d63c74b1c883b03199f4201e60a1dcccef`.

## Retry admission and access publication on the build host

The fake IOS kept a resource-failed read queued through repeated BUSY
responses from the unit gate. The refusals consumed no attempt,
retry count or timer rearm. When admitted, the read used attempt two
with the original remaining retry credit and answered once as
retried. In separate runs, a generation change and loss of the
active-time reserve during the gate delay each stopped the retry and
returned the original MEMORY_ERROR once. When the unit gate stayed
busy through a live port cutoff, the watchdog answered TIME_OUT
once and the DPC released the private block without launching
another transport command. Altered copies that lost the retry action
or cutoff, or charged a refused attempt, failed those checks.

The fake IOS also submitted a retry after an initial result charged
35 ms of admission credit. A terminal refusal restored attempt one
and its port cutoff, left the remaining 1865 ms of credit intact,
and answered NO_DEVICE once. Keeping the old admission proof failed
the credit check.

The unit fake read the disk's information before lock acquisition,
immediately after the final unlock, and after completion. The reads
after unlock and completion reported the successful access. Moving
publication before the final lock or immediately after its unlock
failed the check.

| Host suite | Runs | Checks | Altered copies caught |
|---|---:|---:|---:|
| test-uas | 28 | 87387 | 507 of 507 |
| test-uasfe | 20 | 73585 | 320 of 320 |
| test-msis | 5 | 9478 | 223 of 223 |
| test-msxp | 10 | 2180 | 77 of 77 |
| test-urbad | 18 | 14683 | 265 of 265 |

The Open Watcom and WDK 7.1 amd64 runs passed in every suite that
uses those toolchains. The text and list checks passed, including
their 10 and 54 self-test cases, respectively. Ordinary and LogE9 produced eight driver images
and four port driver images. The x86 drivers passed
both Windows 98 export floors, the amd64 drivers passed their
allowlists, and the x86 storage variants passed the 61-import
WINWDM check. All four port driver images passed their LE checks.

The SHA256SUMS manifest covers all twelve images. Its SHA-256 is
`421b54953c37e1f31e6bbfd548194e96ef07226509270cc972b6cb8a5be33204`.
No guest or emulator ran for these changes.

## IOS deadline from FIFO publication

The Windows 98 SE emulator run uasbsod-it2 recorded two disk write
errors. Both writes returned TIME_OUT from registered ingress on the
first watchdog scan. The IOS clock and QPC trace place the long delay
between the acceptance read and the start of the interlocked FIFO
insertion.

| IOP | Acceptance to publication (IOS clock) | Clock read to insertion (QPC) | First-send time left at scan |
| --- | ---: | ---: | ---: |
| 431993 | 24,758 ms | 24.754 s | -3,757 ms |
| 449842 | 31,063 ms | 31.058 s | -10,062 ms |

For both writes, publication, registration and the watchdog scan had
the same millisecond sample. Each snapshot had two free blocks and
no command owner or port cutoff. The QPC insertion brackets were
about 51 and 69 microseconds. The IOS caller thread was descheduled
while the IOP was private, spending its first-send allowance before
the watchdog could see the write.

The IOS host fixture pauses the caller for 26 s at the push, before
the IOP becomes visible. The watchdog sees no IOP during the pause.
A scan immediately after insertion, while the caller keeps the
record pinned, sees the full 21,001 ms first-send allowance. A stalled
submitted piece reaches 39,999 ms without a callback and answers
once at 40,000 ms across clock wrap. Late handback leaves the callback
count at one. A second IOP spends 21,000 ms in the FIFO before the
first scan and expires one millisecond later without a submission.
The acceptance-stamped-before-push mutant fails the full-budget
check.

The native BOT fixture delays admission by 26 s. The command
completes, with its dispatch sample at the end of the pause and a
6 s active cap from the original 50 s deadline and the 18 s reserve.
The native-launch-stamped-before-lock mutant fails the launch-sample
and active-cap check. Both timing mutants were built and failed at
run time.

The build-host suites passed with no compiler warnings. The counts
include each compiler and configuration run by the suite.

| Suite | Passing checks | Altered copies caught |
| --- | ---: | --- |
| test-uas | 87,387 | 185 engine and 36 policy on each of MSVC 6 and Open Watcom, plus 65 mapper |
| test-uasfe | 73,585 | 320 of 320 |
| test-msis | 9,543 | 224 of 224 |
| test-msxp | 2,216 | 78 of 78 |
| test-urbad | 14,683 | 265 of 265 |

The WDK 7.1 amd64 legs supplied by these suites passed. Text, roadmap
lists, settings, UAS INF and import checks passed with their
self-tests. The settings fixture caught all 6 mutants, the UAS INF
fixture caught all 48 and the import self-test passed all 16 cases.

Ordinary and LogE9 x86 and amd64 builds of the UAS and storage SYS
images passed, with LogE9 using the existing flag. Each x86 build
also produced its PDR. The ordinary comparison builds used
-NoPublishRaiseIrql, which passes RDCU_IV_PUBLISH_RAISE_IRQL=0 to
the x86 compiler. The x86 imports contained both IRQL calls in the
default builds and neither in the comparison builds. The prior
allowlists rejected the two calls in each default x86 image and
accepted each comparison image. Each amd64 comparison SYS differed
from its ordinary counterpart only in the PE timestamp and checksum.

All builds finished with zero compiler and linker warnings. Imports
passed both Windows 98 floors and the amd64 allowlists. The storage
allowlist's 63 imports passed the WINWDM.386 check, and all six PDRs
passed the locked LE object and linker checks. All 18 image hashes
were read back against SHA256SUMS, whose SHA-256 is
`37635b20614fdf3c8efbc37730671d79357a5db9ec017e7d6d77a0393e703052`.
The new images have build-host evidence. A guest reading remains owed.

## IOS publication with interrupts masked

The MSVC 6 object listings show the clock read and interlocked
insertion in all three publication modes. Mode 0 has no protection
around the pair. Mode 1 calls the IRQL helpers for callers below
DISPATCH_LEVEL. Mode 2 saves EFLAGS, executes CLI, calls IvNow and
the interlocked insertion, then restores the saved flags with POPFD.
IvNow calls KeQueryInterruptTime and the integer division helper.
The mode 2 object built with LogE9 has the same masked interval.

The IOS fixture passed 9,553 checks in each mode across MSVC 6,
Open Watcom and WDK 7.1 amd64. It models a dispatch at the sample
seeing the IOP only after protected publication. Each mode caught
all 224 altered copies, including the early acceptance stamp. The
early native launch stamp also failed its BOT deadline check.

The test-uas suite passed and caught all 185 engine and 36 policy
altered copies on each of MSVC 6 and Open Watcom, plus 65 for the
mapper. The test-uasfe, test-msxp and test-urbad suites passed and
caught all 320, 78 and 265 altered copies, respectively. Text,
roadmap lists, settings, UAS INF and import checks passed with
their self-tests. The settings and UAS INF fixtures caught all
6 and 48 altered copies, respectively.

The ordinary mode 2 UAS and storage builds produced both SYS
architectures and both x86 PDRs. The x86 imports passed both Windows
98 floors and contain neither IRQL transition helper. The storage
allowlist passed the WINWDM.386 check. The amd64 imports passed their
allowlists, and the PDRs passed their LE checks with zero linker
warnings. The six image hashes were read back against SHA256SUMS,
whose SHA-256 is
`338b1b263008109796f5b7294b9b079e94e07af9dbaa5b1901099e9cd01aa8f3`.
All readings for the interrupt-masked build are from the build host.

## Interrupt-masked IOS publication by default

The IOS fixture passed 9,553 checks in each of modes 0, 1 and 2
across MSVC 6, Open Watcom and WDK 7.1 amd64. It caught all 224 altered
copies in each mode, including the early acceptance stamp. The native
BOT suite caught all 78 altered copies, including the early launch
stamp. The UAS core suite passed and caught all 185 engine and 36
policy altered copies on each of MSVC 6 and Open Watcom, plus 65 for
the mapper. The UAS front end and URB adapter suites passed and
caught all 320 and 265 altered copies, respectively.

The UAS and storage build scripts used their mode 2 default for the
ordinary and LogE9 x86 and amd64 builds. The x86 imports passed both
Windows 98 floors, the amd64 imports passed their allowlists, and
WINWDM.386 supplied the 63 storage imports on the allowlist. The four
x86 PDRs passed the locked LE checks with zero linker warnings. All
12 images were read back against SHA256SUMS, whose SHA-256 is
`65953d6f6ff892c7ecca640a8228a50c494261c588a07936b5f610191b05a252`.

The ordinary x86 rdcuas.sys rebuild differs from the earlier explicit
mode 2 build in four bytes. At offsets 0xD0 and 0xD1 the linker changed
the low two bytes of the PE COFF timestamp (0x6B110B0A to 0x6B113AD8).
At offsets 0x120 and 0x121 the PE checksum changed with it (0x2A680 to
0x2D64E). Both checksums were verified, and all other bytes match.

## Piece16 and default-size guest runs of the mode 2 default

Every run below is an emulator run of the StoreJet UASLOAD leg
(`sj-load` for Windows 98 SE, `sj-load-me` for Windows ME), 400 MB, three
runs of buffered and unbuffered passes. Piece16 sets
`RdcUsbUasMaxPieceKB=16`. Arms: cli is the ordinary mode 2 build
(fixcli-build/cli-ordinary and cli-ms-ordinary); control is the 0.1.3.0
head without the fixgap commits (ctl-build). The rig's evidence
directory for each run is `uasbsod-<tag>.uasbsod.sj-load[-me]`.

Windows 98 SE, piece16. In every run the rig ended step 8 at its
30-second helper-silence flag, or an error screen replaced that flag.
Either way, few passes completed: cq6 and ctm1 completed two rows each and
all others none. No run showed a crash screen, an I/O error or a
verification mismatch.

| Arm | Runs | Count |
|---|---|---:|
| cli | cla1, cla2, cla3, cq1 to cq10 | 13 |
| control | ctm1, ctm2, ctm3, ctn1 to ctn5, cqx1, cqx2 | 10 |

cqx1 and cqx2 are control runs (ctl-build), not cli runs.
Error screens outside a run, at 700 to 900 s before the load began,
replaced the silence flag in cq2, cq7, cq10 (cli) and ctm2 (control);
cla3 also had one. The control runs cta1 to cta3 and the older-base runs
cba1 and cba2 failed in the queue on the remote host with no evidence (INFRA) and
were resubmitted as ctm and ctn.

Windows ME, piece16. These runs are the evidence to read with care.

| Tag | Arm | Result |
|---|---|---|
| clm1 | cli | CRASH. Three crash screens in run 1 buffered at 810 to 814 s after seq-write id 42 and 43, "Error 0E : 017F : BFF8E64B" |
| clm2 | cli | 4 rows passed, then the 4200 s host limit |
| clm3 | cli | INFRA, failed in the queue, no evidence |
| cqm1 | cli | 4 rows passed, then the 30 s silence flag |
| cqm2 | cli | 3 rows passed, then the 4200 s limit |
| cqm3 | cli | INFRA, the leg ended before step 8 |
| cqm4 | cli | INFRA, no verdict recorded |
| cqn1 | cli | 4 rows passed, then the 4200 s limit |
| cqn2 | cli | 4 rows passed, then the 4200 s limit |
| ctq1 | control | INFRA, no verdict recorded |
| ctq2 | control | 4 rows passed, then the 4200 s limit |
| ctq3 | control | Crash screen "Error: 06 : A2C0 : 00000432" in run 2 buffered at 1769 s after seq-write id 50, after 2 rows passed |
| ctq4 | control | 2 rows passed, one error screen outside a run, then the silence flag |
| ctp1 | control | 4 rows passed, then the silence flag |
| ctp2 | control | INFRA, the leg ended before step 8 |
| ctp3 | control | INFRA, no verdict recorded |
| ctr1 | control | One error screen outside a run, then the silence flag, no row passed |
| ctr2 | control | Run 2 buffered: Disk Write Error dialog at 2908 s after seq-write id 169 and a VERIFY mismatch at seq-read offset 155189248; run 2 unbuffered failed on an error screen; then the 4200 s limit |

The cli arm has 6 valid ME piece16 runs (one crash, four host-limit
and one silence); 3 were INFRA. The control arm has 6 valid runs
(one crash, ctq3; one Disk Write Error with a verification mismatch, ctr2,
which also ended at the 4200 s limit; one other host-limit, ctq2; and three
silence, ctq4, ctp1 and ctr1); 3 were INFRA. Piece16 on ME is
unstable in both arms, and the control arm is no better than cli. The
crash was not diagnosed. Issue 0002
records the verification mismatch; the earlier run me4 (219 MB) had one
too.

Default size, cli. Two runs on Windows 98 SE passed the whole job. On
Windows ME, two runs passed all six rows and the 3 MB copy
check, but the rig recorded STEP 8 FAIL for both because of error
screens outside a run (three in the first, one in the second) at 590 to 650 s, before
the load began. They are judged to be the plug dialog (popup-only); the
rows and the copy passed. Four further default-size runs (two on each system) failed in the
queue on the remote host with no evidence.

Modes 0 and 1 stay compiled into rdcumsiv.c as test-only choices; the
default build selects mode 2. Open Watcom compiles the host fixture but
not rdcumsiv.c; MSVC 6 (x86) and WDK 7.1 (amd64) compile the product file.

## Real UAS drive on Windows ME

A real UAS drive cannot be passed through to an emulator guest from the
Windows build host. The drive (a StoreJet bridge, 174C:5106) was bound to
WinUSB for passthrough, and WinUSB cannot allocate USB streams: QEMU logs
`libusb_alloc_streams: -12 [NOT_SUPPORTED]`, and UAS data transfers need
streams. The ME guest did not find the drive on its UAS interface.

The real drive is therefore read in Bulk-Only only
(`RdcUsbForceBulkOnly=1`, written by the install batch; run rd3r wrote it, as
`E0 UASREG DONE` in its `serial-install.log` shows). There is no command
count for a real drive, so that Windows used Bulk-Only is shown only by the
drive appearing as "USB Disk". UAS on Windows ME is covered by the emulator
readings above, under the emulator-readings rule.

First real-drive run (rd3r, Bulk-Only, one load run): Windows ME found the
drive as "USB Disk" and mounted F:, but the load tool failed to create its
test file on both modes (error 80, the file exists: a file of the tool's own
name was left on the drive by an earlier run) and no data was transferred.
That reading is an infrastructure result, not a reading of the real drive.
The tool now removes a leftover file of its own exact name before creating
it, and touches nothing else on the volume. The real-drive reading is to be
repeated as rd4 and is not completed. The real disk stays attached to the
guest until the leg finishes, after the shutdown wait; a leg that dies leaves
it held only until its QEMU process ends.
## Own-IOS timing counters

The x86 UAS image enables these counters when the NTKERN IOS side starts.
Both Windows 98 export lists include KeQueryPerformanceCounter. Use the
frequency returned at start to convert ticks to microseconds. This needs
no startup calibration delay and assumes neither an invariant TSC nor a
frequency tied to the CPU clock. The IOS route runs on one processor.

The legacy `iotr` lines describe the original phase populations. In
`iotr phase`, `in` runs from READ/WRITE acceptance to the first
calldown dispatch, before gathering. `p` sums side write gather and
bridge preparation, including allocation and the bridge's write copy.
`x` measures entry into the engine submit through its completion
callback. `d` is side completion publication to the calldown pop.
`s` measures a read scatter or copy. `cb` measures the IOS callback
itself, once per IOP. In `iotr return`, `h` is engine completion
through side publication, including the bridge's read copy when present,
and `d` is final scatter (or write retirement) to IOS callback entry.
The phases have different sample populations. For instance, a read
scatter only contributes when bytes are copied. A command that reaches
the engine may complete inline or include an engine queue delay.

`iotr wait` gives the previous piece's engine completion to the next
piece's engine submit (`g`), a wait for a reserve block (`r`), and the
subset of those waits that started with a depleted reserve (`f`).
`p` and `l` report how long the existing depth-one continuation took
and how much it exceeded its nominal 1 ms delay. `iotr samples` gives
the matching counts and the engine completion count (`x`).
`iotr ios` gives the total calldown turns, their maximum duration,
clock frequency, and turns and batch limits hit at depth one
(`d1` and `b1`). Depth is sampled at both ends of the turn. The
bus and Tree use a fixed telemetry record that has no phase fields.
These averages go through the existing driver log.

LogE9 sends the same phase lines to port E9. Its 10 ms timer also
publishes per-window turns and histograms at intervals of at least
one second. The turn category is `i` for the calldown, `a` for the
URB adapter, `w` for an executor pass, `d` for a deferred worker
invocation and `r` for IOS refill work. The turn fields are hexadecimal
counts of turns (`n`), items popped or dispatched (`i`), completions
retired (`c`), and turns that hit a budget (`b`). `pi` and `pc` are
peak items and completions in one turn. `t` is the maximum dwell in
raw ticks. The calldown item count includes raw registrations, ready
actions, ingress and waiter dispatches, stopped and expired answers,
and reclaimed records. The adapter counts queued slots and real URB
answers, while the timer line's `irp` counts arrivals at its IRP
completion routine. The controller's ISR and DPC are below this layer.

`iotr h<category>` has 21 four-digit hexadecimal counts, one per
millisecond through 19 ms and an overflow bucket for 20 ms and above.
An exported count saturates at ffff. `iotr long` immediately records a
finished turn over 20 ms. Worker dwell is elapsed time, so includes
preemption and waits inside a worker routine. `iotr late` reports a
timer callback over 50 ms late with the current window's maximum
dwell, completion and turn counts across both measured DPCs, and
the URB IRP arrivals. `iotr timer` gives each window's maximum lateness
and IRP arrivals. A timer delay indicates delayed ring-0 dispatch.
Only a workload that also observes ring 3 can establish starvation.

### Cumulative snapshots

The ordinary x86 UAS and storage images publish the counters described
in record 0095. The split transport intervals sum the contributing
attempts of each retired IOS piece. With several URBs in flight their
leg and queue intervals may overlap. The data-leg histogram counts
each completed data URB with one exclusive upper bound in microseconds.
The size histogram counts requested IOS pieces, with inclusive bounds
in KiB. The READ and WRITE URB averages and the shared DPC hops per
piece are in thousandths. Adapter run, slot and maximum-slot counters
are tracked separately. The existing ingress and callback populations
are per IOP. Pause and lateness samples apply to timer expiries.

The counters are off by default and every install or update writes the
switch as 0. Turn them on first: set `RdcUsbUasPerf` to 1 under
`HKLM\SYSTEM\CurrentControlSet\Services\RdcUsb` and restart Windows.
Then run the Windows 98 SE and ME tests and include the corresponding
registry exports and USB Tree reports. The storage
key also covers the built-in Bulk-Only and CBI transport paths. The
reserved `hcd-split n/a` line has no class-side measurement.

On the build host, `test-msis`, `test-uas`, `test-uasfe`, `test-msxp`
and `test-urbad` each exited 0. The MSVC 6 and Open Watcom IOS
performance legs each ran 2790 checks with no failures. The matching
WDM adapter legs each ran 1186 checks with no failures. The altered
copies caught missing piece and retry counters, protocol traffic
counted as payload, early active publication, publication at raised
IRQL and a missing final snapshot. The ordinary and LogE9 x86 SYS
files passed both Windows 98 import floors. Both PDR builds had zero
linker warnings and no module imports. Owed for these snapshots: a
registry export of the UasPerf key from a 98 SE and an ME guest, and the
laptop run with the speed kit (CrystalDiskMark with the counters off and
on, and its UASPERF.REG export).

The follow-up host cases exercise the zero switch with and without
LogE9, restart after the last executor leaves, full stop and restart,
and heartbeat sampling under the timing lock. The storage model
distinguishes a refusal before the first URB from a command that sends
a protocol URB but never sends data. It also checks that a local answer
clears an earlier attempt's timestamp and that an asynchronous request
outside disk snapshot tracking keeps the legacy piece flag.

All five follow-up host suites exited 0. The ordinary WDM performance
legs ran 1676 checks each on MSVC 6 and Open Watcom. The combined MSVC 6
LogE9 performance leg ran 1677 checks. The storage performance legs
ran 811 checks each on MSVC 6 and Open Watcom. Those legs reported zero
failures. The kernel adapter suite caught all 151 altered copies and
the storage transport suite caught all 97. The MSVC 6 preprocessor
rejected performance without IOS instrumentation and accepted the pair.
The AEP compile matrix showed a shutdown tracing call in the LogE9
and performance configurations.

The ordinary and LogE9 builds exited 0. Each x86 SYS passed both
Windows 98 import floors, and each amd64 SYS passed its allowlist.
The four x86 import tables contain ZwOpenKey, ZwCreateKey,
ZwQueryValueKey, ZwSetValueKey, ZwClose, InterlockedExchange and
InterlockedIncrement. Both PDRs linked with zero warnings in both
builds. The separate WINWDM.386 source check found all 66 names from
the storage image's x86 allowlist in a checkout with the required
ZwLoadDriver binding. The registry exports and the laptop run named
above are still owed.

## IOS ingress and larger requests

On an NTKERN LogE9 build, `iopr` and `iopw` report a registered
disk READ or WRITE. All fields on those lines are hexadecimal.
After the prefix come the IOP pointer, eight-digit registration
sequence, byte count, 16-digit LBA, eight-digit IOR flags joined
to a two-digit logical fragment count, two joined eight-digit
fragment lengths, and the joined physical DCB byte limit (eight
digits), SG limit (two digits) and demand bits from the original
DCB (eight digits). The IOR flags carry scatter-gather (00000002),
double buffer (00000040) and too big (08000000). The fragment count
covers the bytes of the IOP, up to 255 descriptors. Zero fragment
lengths fill the unused fields. An arrival of 63 KiB reads
`0000fc00` in the byte count. Examine the IOP sequence as well as the
pointer, since IOS can reuse the pointer for a later arrival.

Each `iopp` line carries that hexadecimal sequence and then the
decimal piece number, byte offset and size. It marks a piece the side
planned. A retry of the same piece does not make a new piece. A
diagnostic DPC prints `ioph bytes` and `ioph pieces` for active
one-second windows. The six decimal byte counts have upper bounds
4, 8, 16, 32 and 64 KiB, with the last bucket above 64 KiB. The six
piece buckets cover 0, 1, 2, 3-4, 5-8 and more than 8 pieces per
finished IOP. Ingress and finish can fall in different windows.

Use `RdcUsbUasMaxRequestKB=256` as a rig setting line. The field accepts
up to four digits for the 1024 KiB case. Without a smaller bus, device,
pipe or piece limit, the effective sizes at 128, 256, 512 and 1024 KiB
are 131072, 262144, 524288 and 1048576 bytes. Each successful disk
reservation takes two blocks of its DCB size. If it cannot provision
both large blocks, the disk uses the 64 KiB DCB and storage-unit limit
with 16 SG entries. The pipe can still carry the negotiated capacity
for another LUN. The NTKERN large disk DCB carries 255 SG entries
and rounds its request limit down to a whole block. Each timed
bridge request allocates just the actual CDB's payload plus its
headers. A buffer shortage follows the existing unsent retry path.

The build-host vectors include exact and just-over sizes, 512 and
4096-byte blocks, a one-command 1 MiB IOP, a split 2 MiB IOP, a
logical list crossing the 32-bit LBA boundary, a short or malformed
list, a 256th descriptor, and a separate smaller piece knob. They
exercise partial reserve allocation, the image-wide budget, a
large KEPT block and its work-context refill, large DMA copies in
both directions, allocation failure before submit and a bridge
request above the engine maximum. The per-command caps at full
size are 6, 8, 12 and 20 seconds for ordinary data. A command with
unconfirmed readiness keeps its wake allowance. The IOP deadline, admission credit
and recovery reserve still bound every attempt and continuation.

On LogE9 UAS, `uas copy` records direction, IOP sequence, bytes and
elapsed microseconds for a bridge copy above 64 KiB. The measured
interval excludes issuing the log line. Compare it with the existing
gather, scatter and whole-turn counters. The build host exercised
copy lengths and lifetime without measuring a Windows DPC. IOS
pointer residency and scatter-list stability, 4096-byte DCB
acceptance by IOS, bus DMA segmentation and large-copy DPC dwell
still need readings on Windows 98 SE and ME.

### S1 build-host results

All baseline checks passed. Counts sum the checks across each suite's
compiler legs. The mapper-only leg of test-uas repeats the front-end
baseline checks.

| Suite | Baseline checks | Altered copies caught |
|---|---:|---:|
| test-uas | 13916 plus 75935 in the mapper leg | 185 engine and 36 decision variants per compiler, plus 65 mapper variants |
| test-uasfe | 75935 | 323 of 323 |
| test-msis | 11358 | 228 of 228 |
| test-msxp | 2244 | 80 of 80 |
| test-urbad | 14683 | 99 of 99 pure adapter, 135 of 135 kernel adapter, 15 of 15 Bulk-Only, 16 of 16 MIDI |

MSVC 6 and Open Watcom ran in all five suites. WDK 7.1 amd64 ran in
test-uasfe, test-msis and test-urbad. The new altered copies exercised
invalid or ignored registry limits, an override above the bus grant,
the legacy gather bound on the large path, excess SG descriptors,
an unbounded reserve budget, a flat timeout, loss of the wake allowance,
a unit or bridge accepting an oversized command, and a truncated
DMA write copy.

The source text, lists, UAS INF (199 checks) and settings checks passed.
Ordinary and LogE9 packages contain the two x86 SYS images with their
x86 PDRs and the two amd64 SYS images. The SYS imports passed both
Windows 98 floors and the amd64 allowlists. The x86 storage variants
also passed the 61-import WINWDM.386 check and the four x86 PDRs passed
the LE checks with zero linker warnings. The image builds emitted zero
compiler warnings.

All twelve image hashes were read back against SHA256SUMS. Its SHA-256
is `21863c0ce76df058c6a80599801573585cfbdbcfd80234d8019a5279d40d2e3f`.

## Fixed payload cost on the build host

A build-host microbenchmark timed the old and new copy and fill code
on reused 64 KiB buffers with a performance counter. Each entry is the
median of seven samples of 10,000 calls in microseconds per call.
The unaligned case advances the destination by one byte.

| Compiler | Alignment | Copy before | Copy after | Fill before | Fill after |
|---|---|---:|---:|---:|---:|
| MSVC 6 x86 | Aligned | 17.356 | 0.478 | 0.455 | 0.426 |
| MSVC 6 x86 | Unaligned | 18.155 | 0.625 | 0.578 | 0.586 |
| Open Watcom x86 | Aligned | 26.263 | 0.705 | 20.928 | 0.453 |
| Open Watcom x86 | Unaligned | 25.447 | 0.718 | 20.301 | 0.550 |
| WDK 7.1 amd64 | Aligned | 26.539 | 0.502 | 1.019 | 0.427 |
| WDK 7.1 amd64 | Unaligned | 25.126 | 0.593 | 1.028 | 0.600 |

The compiler listings show dword string copy and fill in the bulk
paths. MSVC 6 already compiled the old fill to string instructions.
With its aligned figures, two copies save about 33.8 us and skipping
the WRITE payload fill saves about another 0.5 us at 64 KiB. READ
retains its fill. These are CPU costs for reused host buffers. No
Windows 98 SE or ME DPC phase was timed.

The memory vectors compare forward copy with a byte loop over all
small alignments, tails and overlapping offsets. The bridge tests
poison pool storage, verify a full payload overwrite for a WRITE, and
model a short failed READ with clean handback whose reported prefix
includes unwritten bytes. Those bytes are zero and the caller's suffix
is unchanged. Altered copies that cleared the WRITE payload or exposed
the dirty READ payload failed. The WDM host test verified the exact
clear boundary against a poisoned pool allocation.

## Direct native IOS calldown

The build-host side answered one 12-piece successful depth-one IOP.
The first turn sent one piece. An external completion requested one
wake. Each interior completion retired one DONE and sent the next
piece in one turn, with no extra publication kick or budget pause.
An inline three-piece IOP used six actions in one turn and issued one
final callback. A separate inline burst hit the eight-action bound
and resumed in later turns. The stopped-unit vector still answered
reentrant submissions once each without nested callbacks.

The wake vectors covered direct idle insertion, coalescing while a
turn owns the wake, and a relay owed at exit. A DONE arriving after
the final ready scan requested a new wake and was answered once in
the next turn. A stale direct DPC could not consume the armed budget
pause. The late-wake, redundant SEND and DONE, and early-timer
altered copies failed these checks.

For ordinary asynchronous pieces the change removes an IOS relay
execution from each off-turn DONE and one from isolated IOP ingress.
At the source comparison's illustrative 2 to 20 us per serialized
queue wait, that is 2 to 20 us per interior piece and 4 to 40 us per
isolated IOP. Inline SEND and DONE publication also skips scheduling
when the current action scan owns it.

On the built trace images, d1 and b1 count turns at sampled depth one
and the subset at a budget limit. The supplied trace-build tree
contains drivers and build output. The depth-one checks rely on the
build-host side model. Actual in, prep, submit-to-done, DONE-to-DPC,
scatter and callback timings still need measurements on Windows 98
SE and ME. The 1 ms pause remains a batch-limit yield.

### S2 build-host checks and images

The totals sum each suite's compiler legs. The mapper leg of
test-uas repeats the front-end baseline checks.

| Suite | Payload checks | Calldown checks | Altered copies caught in the respective runs |
|---|---:|---:|---|
| test-uas | 13916 plus 75935 in the mapper leg | 13916 plus 75935 in the mapper leg | Both runs had 185 engine and 36 decision variants per compiler, and 65 mapper variants |
| test-uasfe | 75935 | 75935 | 323 of 323 in both runs |
| test-msis | 11358 | 11918 | 228 of 228, then 233 of 233 |
| test-msxp | 19670 | 19670 | 82 of 82 in both runs |
| test-urbad | 14709 | 14709 | Both runs had 99 pure adapter, 136 kernel adapter, 15 Bulk-Only and 16 MIDI variants |

MSVC 6 and Open Watcom ran in all five suites. WDK 7.1 amd64 ran in
test-uasfe, test-msis, test-urbad and the mapper leg of test-uas.
The source text, lists, settings and UAS INF checks passed. The UAS
INF check read 199 cases. The import checker passed 16 self-test
cases and the adapter build rejected its eight altered layout or
constant copies in each run.

The ordinary and LogE9 builds contain x86 UAS and storage SYS and
PDR images and amd64 SYS images. The SYS imports passed both 98
floors and the amd64 allowlists and matched the S1 binaries exactly.
The x86 storage images also passed the 61-import WINWDM.386 check.
The images built with zero compiler warnings and the four PDRs
passed the LE checks with zero linker warnings.

All twelve final hashes were read back against SHA256SUMS. Its
SHA-256 is
`5934f86a1d19d1864a1e5f5ab08cb5835bad06b90136c84fbe1f0eec7cceb09a`.


## S3 deferred bridge reserves

The side test issued one linear 65536-byte WRITE with the allocator
disabled after unit arrival. It reached the fake transport as one
piece and completed once with IOS success without another allocation.
The bridge test independently disabled its host allocator after
provisioning and verified the exact 65536-byte private WRITE payload.
A dirty reused READ block exposed zeros in the reported but unwritten
prefix, and left the caller's suffix intact. The storage transport
passed the same reserve to deferred REQUEST SENSE.

With all bridge blocks occupied and one KEPT, the side held the
next WRITE pending while work allocation failed. A later work turn
replaced the missing block. The WRITE resumed with 20 ms charged to
admission across clock wrap and its original deadline and attempt.
An unsent wait at the exact credit boundary returned IOS timeout.
With a live DMA owner instead, the watchdog retired the block and
work replaced it before handback. Later clean handback freed the
retired block in work and issued no second callback. A completion
without handback kept the allocation charged.

On x86 each unit provisions two side blocks of payload plus 304
bytes and three bridge blocks of payload plus 496 bytes. These are
the bytes requested of the pool, excluding allocator overhead.
The ordinary and LogE9 objects agree on these sizes.

| Configured payload | Pool charge if provisioned | Published ceiling when capacity is available |
|---|---:|---:|
| 64 KiB | 329776 bytes | 64 KiB |
| 128 KiB | 657456 bytes | 128 KiB |
| 256 KiB | 1312816 bytes | 256 KiB |
| 512 KiB | 2623536 bytes | 512 KiB |
| 1024 KiB | 5244976 bytes, above the budget | 64 KiB |

The side test also injected a failure partway through bridge
provisioning. The partial pools were released before the 64 KiB
fallback was advertised. A unit with an incomplete minimum pool
did not publish a DCB. Two units competing for the image budget
exercised the larger limit and fallback together. The 4 MiB bound
includes the default side blocks and the retained DMA allocations.

LogE9 uses ioalloc b for bridge allocations and ioalloc s for
side reserve allocations. Individual lines carry hexadecimal byte
counts, an allocation result, IOP and attempt where applicable,
the reserve count when available, and elapsed microseconds. The
once-per-second hb and hs lines show the six payload classes in
ascending order and that window's failures. Work provisioning
has no IOP or attempt. The ordinary x86 UAS image has no ioalloc
format string. The Windows 98 SE failure threshold and the
Windows ME Disk Write Error remain guest readings owed.

| Suite | Build-host checks | Altered copies caught |
|---|---:|---|
| test-uas | 13916 plus 75935 in the mapper leg | 185 engine and 36 decision variants per compiler, plus 65 mapper variants |
| test-uasfe | 75935 | 324 of 324 |
| test-msis | 12388 | 238 of 238 |
| test-msxp | 19714 | 86 of 86 |
| test-urbad | 14709 | 99 pure adapter, 136 kernel adapter, 15 Bulk-Only and 16 MIDI variants |

MSVC 6 and Open Watcom ran in all five suites. WDK 7.1 amd64
ran in test-uasfe, test-msis, test-urbad and the mapper leg of
test-uas. Text, lists, settings and UAS INF checks passed. The
UAS INF check read 199 cases and caught 48 altered copies. The
text, lists and settings self-tests read 10, 54 and 21 cases.
The import checker passed 16 self-test cases and the adapter build
rejected its eight altered layout or constant copies.

The ordinary and LogE9 builds produced x86 UAS and storage SYS
and PDR images and amd64 SYS images with zero build warnings.
SYS imports passed both Windows 98 floors and the amd64 allowlists.
The x86 storage images passed the 61-import WINWDM.386 check.
All four PDRs passed the locked LE object and linker checks.
All twelve hashes were read back against SHA256SUMS. Its SHA-256 is
`c52956333606cf1c42d1413b5d6d980e01cb3002c1ef3b4ad315d2b44c18d438`.

## Task 5.9: 98 SE emulator readings of the taken-over speed work

Candidate: the source of the 256 and 512 KiB images named in the table below (their SHA-256 digits are given there) with `RdcUsbUasMaxRequestKB` 256 or 512 (the default stays 64). Baseline: FD `main`, same build script. Rig: the StoreJet load leg (`sj-load`, Windows 98 SE, QEMU `usb-uas`, UASLOAD buffered and unbuffered runs with data compare, then an unbuffered size sweep), through guestq on the second remote machine, 98 SE base `w98se-nonusb`, shipped 0.1.1.0 package with the images below swapped in. Readings: the main baseline at 64 KiB and the candidate at 256 KiB and at 512 KiB (all ordinary images), and the main baseline with LogE9 images. The emulator is TCG, so its MB/s are not a hardware speed; only the ratios and the command counts are read.

| Reading | Images (x86 rdcuas.sys, rdcumsc.sys SHA-256, first eight digits) | UASLOAD unbuffered write and read MB/s, runs 1 and 2 | errors, verify | UAS commands seen |
| --- | --- | --- | --- | --- |
| main baseline, 64 KiB, ordinary | a600b0f8.., 0b4590ea.. | 4.17/4.36, 4.86/4.29 | 0, 0 | 107,585 |
| candidate, 256 KiB, ordinary | 981abbaf.., aeffcd4f.. | 10.29/9.36, 10.92/11.85 | 0, 0 | 72,168 |
| candidate, 512 KiB, ordinary | 981abbaf.., aeffcd4f.. | 8.91/9.42, 10.97/12.0 | 0, 0 | 66,914 |

Unbuffered sweep, 32 MB region, write and read MB/s: baseline 128 KiB requests 1.6 and 1.5; 256 KiB setting 128 KiB requests 6.4 to 7.0 and 10 to 12; 1 MiB requests about equal (7.2 to 7.7 write, 12 to 14 read). The effect is at 128 to 512 KiB requests, where the baseline cuts each request into 63 KiB pieces.

Read: no freeze, no error screen, no data difference in any of the 12
UASLOAD runs. Every reading's step 8 ended FAIL by the rig's own 3000 s host
limit with the helper stream still active (the post-load copy stalled: the
last COPYSTEP is compare-to or compare-back and only heartbeats follow,
not the sweep); the driver showed no stall. The 0.1.3.0 baseline does not
differ in this respect (the ordinary and the LogE9 baseline readings ended the same way). Windows
ME was not read. Request sizes in a LogE9 trace and requests in flight:
the candidate reading at 256 KiB with LogE9 images was still running at hand-off; the baseline reading with LogE9
images carries the counters.

Not shown: any hardware speed; queue depth above one (the side keeps one request in flight on this path); xHCI98's 200 MB/s. The real-laptop CrystalDiskMark reading (task 5.9-R) is the maintainers'.

## Task 5.9: 98 SE and ME readings at 64 KiB with the review fixes

Candidate: `wt/uas59` at `bcb13812`, default request size 64 KiB (no `RdcUsbUasMaxRequestKB`). Rig and package as the section above (StoreJet load leg, QEMU `usb-uas`, shipped 0.1.1.0 package with the images swapped in), second remote machine. Readings with ordinary images and with LogE9 images. Images (x86, first eight digits): rdcuas.sys 0874c90d (ordinary) and 6a81872a (LogE9), rdcumsc.sys 24c5b038 (ordinary); the full hashes are in each reading's result.json. The emulator is TCG: only ratios and counts are read.

| Reading and system | UASLOAD unbuffered write and read MB/s, runs 1 to 3 | errors, verify |
| --- | --- | --- |
| ordinary images, 98 SE | 9.97/11.74, 9.65/11.24, 8.47/9.84 | 0, 0 |
| LogE9 images, 98 SE | 7.91/8.46, 7.31/8.57, 8.10/9.43 | 0, 0 |
| LogE9 images, ME | 11.46/12.30, 10.53/11.17, 11.36/12.44 | 0, 0 |

The main baseline at 64 KiB read 4.17/4.36 and 4.86/4.29 (runs 1 and 2,
the main baseline reading with ordinary images), so the default size now runs at about twice the
baseline in this emulator, level with the earlier 256 KiB setting. No
freeze, no error screen in a run, no data difference in any of the 18
runs. The three ME screens outside a run are the New Hardware Found
dialogs of the install boot. Step 8 of the 98 SE legs ended at the rig's
own 4200 s host limit after the post-load copy stalled (the last COPYSTEP
is compare-to or compare-back, then only heartbeats), not in the sweep, as
in the earlier readings. The ordinary-image ME leg at `bcb13812` ended in the
rig's install boot ("guest did not finish evidence capture and switch
off") before any driver run; the LogE9 ME leg of the same images passed.
The LogE9 trace shows pieces of 63 KiB (64,512 bytes) and one request in
flight; zero-copy data and more than one request in flight are not done
(design record 0089: IOS may reuse the caller's buffer after its deadline
while the controller still owns the transfer). Hardware speed and xHCI98's
200 MB/s are not shown; the real-laptop reading is task 5.9-R.

## Task 5.9: 98 SE and ME readings with the calldown raw-IOP path

Candidate: `wt/uas59` at `cb821e71` (section 16 of record 0089), default 64 KiB request size, 400 MB UASLOAD, three runs each of buffered (buf) and unbuffered (nb). Every figure is write/read in MB/s.

Hashes. Ordinary x86 `rdcuas.sys` `3bf0aac56bb0cf0e19408a083aa42174981d41b746cafceec2bedbabcbffe4e8`, x86 `rdcumsc.sys` `7027c28268516af7fce350583d78423ce5625b16c01a7d46d76ae16a5d9755c1`. LogE9 x86 `rdcuas.sys` `ae8daebc5669d03490484d6e08dcbd6e55e5d5a1c0ca1cd49c2c5d75cc383574`, x86 `rdcumsc.sys` `5d2beced9d97f8b2c606f245d1b9d1149a769120cbe6819125ddfa76c108b97a`. Packages: `cb821e71` ordinary `7d3b9173ca7812272c48bfc57247ef6d14d1018a8c48d63b2161f73016e2b27f`, `cb821e71` LogE9 `976aa44434b86c39674f490bd70642cefb7cc21a8f53029be5c665e17ee99f11`, `cb821e71` laptop kit zip `2c02e4e708c9d2176918a17d51602f9e4f351703225eff5c9e7935c507941c01`, `2b93de08` ordinary `e561874a359c99def6efe8ecf2eb5a7733d678f80989b31da6d7ffd2db3c823a`, `2b93de08` LogE9 (both systems) `9d27134787a3609f0610459f4aa90acf0ca4c77ca51a16ee30ee9d3ebead996c`, main baseline ordinary `2ff1d0f43b784914d1c77925f23f4791a41fe49339bae14b0aeb51f4bc66007d`.

98 SE, runs 1 to 3:

| Reading | buf | nb | errors, verify |
| --- | --- | --- | --- |
| main baseline | 3.49/7.84, 2.89/11.54, 3.21/12.48 | 4.68/5.07, 5.42/6.18, 6.25/5.88 | 0, 0 |
| `2b93de08` ordinary | 4.04/10.7, 2.42/13.02, 3.17/15.83 | 8.91/7.87, 8.16/9.07, 9.34/10.89 | 0, 0 |
| `cb821e71` ordinary | 4.29/9.84, 2.5/11.43, 2.57/15.86 | 10.05/11.62, 6.86/9.24, 9.34/11.03 | 0, 0 |
| `cb821e71` kit zip | 4.3/8.78, 3.19/16.47, 3.23/15.55 | 9.17/11.18, 9.11/9.32, 7.52/9.24 | 0, 0 |
| `cb821e71` LogE9 | 3.65/8.97, 2.66/10.63, 2.57/11.81 | 8.03/8.97, 6.69/7.06, 7.16/7.81 | 0, 0 |

ME, runs 1 to 3:

| Reading | buf | nb | errors, verify |
| --- | --- | --- | --- |
| main baseline | 2.61/8.1, 2.34/3.65, 2.14/7.11 | 9.0/10.97, 8.57/11.15, 10.34/11.22 | 0, 0 |
| `2b93de08` ordinary | 2.15/7.51, 2.6/8.29, 2.37/7.84 | 10.18/11.85, 10.98/12.47, 11.16/12.34 | 0, 0 |
| `cb821e71` ordinary | 2.48/8.16, 2.26/8.2, 2.47/8.47 | 11.48/13.94, 13.2/14.23, 12.8/13.85 | 0, 0 |
| `2b93de08` LogE9 | 1.91/6.53, 2.04/7.18, 1.97/6.78 | 9.16/9.82, 8.59/9.6, 9.23/9.78 | 0, 0 |
| `cb821e71` LogE9 | 1.64/7.12, 2.43/5.86, 2.46/5.76 | 8.42/9.9, 10.69/11.63, 10.86/11.56 | 0, 0 |

Read: no error screen and no data difference in any run; every command went over UAS.
- 98 SE: cb821e71 shows no gain over its predecessor 2b93de08. The buffered reads were 10.7, 13.02 and 15.83 at 2b93de08 and are 9.84, 11.43 and 15.86 at cb821e71. Unbuffered writes are in the same range; unbuffered reads average 9.28 at 2b93de08 and 10.63 at cb821e71, a rise driven by run 1 (7.87 to 11.62) that the later runs do not repeat. There is no consistent gain. The rise over the main baseline was already present at 2b93de08, so it belongs to the earlier commits (section 15), not to section 16.
- ME: cb821e71 gains about 15 percent over 2b93de08 on unbuffered writes (10.2 to 11.2 now 11.5 to 13.2) and on unbuffered reads (11.9 to 12.5 now 13.9 to 14.2). Buffered ME stays within noise (about 1 to 5 percent).
- This is not the xHCI98 rate.
- The readings with LogE9 images are slower than those with ordinary images because the 10 ms trace timer and the port E9 output cost time; compare LogE9 readings with each other only.

Job outcomes. All jobs ended FAIL in the queue (exit 4), none for a data reason. The 98 SE legs (ordinary, kit zip and LogE9 images at cb821e71) reached the rig's 4200 s host limit while the step ran; 98 SE does not reach shutdown in this rig. The ordinary-image ME leg at cb821e71 showed one error screen outside a run, at 646 s: the benign "New Hardware Found: USB Attached SCSI Storage (RDC)" install dialog. The LogE9 ME leg at cb821e71 reported two error screens outside a run (exit 4), not opened, and powered off by guest shutdown.

The changed path in a LogE9 reading (LogE9 images at cb821e71 against LogE9 images at 2b93de08, on ME and on 98 SE, summing the `iotr i` calldown lines of the whole run):

| System | reading | calldown turns | completions | turns per completion |
| --- | --- | --- | --- | --- |
| 98 SE | `2b93de08` LogE9 | 330513 | 144941 | 2.28 |
| 98 SE | `cb821e71` LogE9 | 234600 | 141680 | 1.66 |
| ME | `2b93de08` LogE9 | 460167 | 236759 | 1.94 |
| ME | `cb821e71` LogE9 | 348794 | 236988 | 1.47 |

The same workload takes about 27 percent fewer calldown turns per completion on 98 SE and about 24 percent fewer on ME. That is consistent with the in-turn registration of a raw IOP published by the callback and the dropped trailing kick, but the counts alone do not name the mechanism. Heartbeat teardown: the trace timer is cancelled at removal in 60a58940. The ME LogE9 guests (at 2b93de08 and cb821e71) powered off by guest shutdown with the image loaded and no hang seen (the two error screens of the cb821e71 leg were not opened); the logs carry no separate heartbeat-stop line, so the reading shows a clean shutdown, not the cancellation itself. 98 SE never reaches shutdown in this rig.

Not shown: any hardware speed.

## Task 5.9: readings with the READ pre-clear removed and the performance snapshots

Candidate head 6f7d679d, readings with ordinary images and with LogE9 images,
emulator StoreJet legs sj-load (98 SE) and sj-load-me (ME) on the same
remote QEMU host as the earlier readings, compared with the main baseline
and with `cb821e71` ( the same READ and request code as the base of this
work, `fafb06d8`). In this build the counters were on by default (the
rig's INFs carry no RdcUsbUasPerf value, which then meant on).
Package SHA-256: ordinary d1ba7bf15bc9e7eae7bf936d76bf787ae8400627c14e7047d4cdfa2162b066fa,
LogE9 0568698c4b092950dcc88da1c7b84c80f94009d8eaf08fe0aa5446470edbc2fb.
Ordinary images: rdcuas.sys 360f4316114742ecf72d637ddaf72c16336976f6f8dea3af423737d78255f0c5,
rdcuasio.pdr 0defb4f12512819d5f578ced6f21b85f8a8e751cd8253e3e410b8a0775c4ac44,
rdcumsc.sys 1f3ecf375334c6e037fe69497ef1fcc994f258f0732deeb2724b864e012e6db3,
rdcumsio.pdr e976feb8cebde43fb8c5a9fe64508ec8dffe312cf7e317859cce03d862289547.

All six runs of every leg passed with no errors, no verify differences and
no UASLOAD failure. The job-level verdicts match the earlier readings: the
98 SE legs reach the step host limit with poweroff unconfirmed, as the main
baseline and cb821e71 did, and the ME legs show the error screen outside a run that cb821e71
showed (LogE9 images: two screens); the ME poweroff is unconfirmed here as it was at
bcb13812 with ordinary images and at 2b93de08 with LogE9 images. Every figure is write/read in MB/s, runs 1 to 3.

| System | Reading | buf | nb |
| --- | --- | --- | --- |
| 98 SE | `cb821e71` ordinary | 4.29/9.84, 2.5/11.43, 2.57/15.86 | 10.05/11.62, 6.86/9.24, 9.34/11.03 |
| 98 SE | `6f7d679d` ordinary, counters on | 3.08/8.74, 2.25/12.61, 2.48/13.78 | 7.02/8.48, 7.53/8.2, 7.74/8.29 |
| ME | `cb821e71` ordinary | 2.48/8.16, 2.26/8.2, 2.47/8.47 | 11.48/13.94, 13.2/14.23, 12.8/13.85 |
| ME | `6f7d679d` ordinary, counters on | 1.8/6.94, 1.82/7.09, 1.91/6.05 | 9.09/10.03, 8.93/8.92, 9.42/10.23 |

Read: on ME head 6f7d679d is below cb821e71 in every column. Unbuffered writes are
8.9 to 9.4 against 11.5 to 13.2 and unbuffered reads 8.9 to 10.2
against 13.9 to 14.2 (about 20 to 37 percent lower); buffered reads
6.1 to 7.1 against 8.2 to 8.5. On 98 SE the unbuffered figures sit at
or below the bottom of the cb821e71 range (writes 7.0 to 7.7 against 6.9 to
10.1, reads 8.2 to 8.5 against 9.2 to 11.6). Against the older
main baseline the figures overlap. The cause is not shown by these
readings: the counters were on, the READ path had changed and the cb821e71
reading ran at another time on the shared host. The on/off reading in the
next section separates the three. An emulator ratio is not a hardware
speed.

## Task 5.9: counters off and on against the baseline on 98 SE and ME

Head 03659714 (the counters are off unless RdcUsbUasPerf is 1, a read that
reports more bytes than asked is refused, the final snapshot follows the
drain), emulator StoreJet legs sj-load (98 SE) and sj-load-me (ME) on the
same remote QEMU host, three readings started close together:

- baseline: the package of `cb821e71` ( the same READ and request code
  as the base of this work), rerun.
- counters off: the new code at 03659714, counters off (the rig's INFs carry no RdcUsbUasPerf
  value).
- counters on: the new code at 03659714, counters on (RdcUsbUasPerf 1 written at install).

Package SHA-256: baseline `7d3b9173ca7812272c48bfc57247ef6d14d1018a8c48d63b2161f73016e2b27f`,
counters off and on `483633632f63e7655c03a1c74de6cb966dcd429271f2cbbed75e437238b2eb00`.
Ordinary images of the new code: x86 rdcuas.sys
`05c0b3d82010a1d379aadb8ba599b2d4cbf70e1159f1c8c5c76ea0284ec4a973`,
rdcuasio.pdr `0defb4f12512819d5f578ced6f21b85f8a8e751cd8253e3e410b8a0775c4ac44`,
x86 rdcumsc.sys `73af27ebb7cc62f4b5e3975d2dda3024bdf0ba806818a8815793db99fef7e29b`,
rdcumsio.pdr `e976feb8cebde43fb8c5a9fe64508ec8dffe312cf7e317859cce03d862289547`.

All 36 runs passed (3 runs, buffered and unbuffered, 2 systems, 3 readings)
with no errors, no verify differences and no UASLOAD failure. Job verdicts
match the earlier readings: the 98 SE legs reach the step host limit with
poweroff unconfirmed; the ME legs power off by guest shutdown. The
screens the rig flagged outside a run on ME (baseline 1, counters off 3, counters on 1) are
the benign "New Hardware Found: USB Attached SCSI Storage (RDC)" dialog
of the driver install, not an error. The counters-on reading itself took no
registry export, but its system disks, read afterwards with the same
offline reader as the counters-on reading at package ba7492f4 (readback files saved with that reading's),
hold the RdcUsb\UasPerf\Uas snapshot (ME Seq 205, 98 SE Seq 182), so the
counters did run there. Every figure is write/read in MB/s, runs 1 to 3.

| System | Mode | baseline | counters off | counters on |
| --- | --- | --- | --- | --- |
| 98 SE | buf | 3.42/11.09, 3.66/14.86, 2.79/13.73 | 4.84/11.33, 3.35/14.2, 2.64/12.48 | 3.79/9.16, 2.32/12.81, 2.63/13.33 |
| 98 SE | nb | 8.12/10.54, 8.35/9.1, 7.33/9.37 | 9.76/11.17, 9.8/10.91, 8.45/10.06 | 8.45/10.3, 7.82/8.51, 8.29/9.81 |
| ME | buf | 2.09/8.84, 2.67/7.46, 2.35/7.42 | 2.16/8.99, 2.26/7.01, 1.98/7.47 | 2.63/7.33, 2.04/5.91, 1.95/7.0 |
| ME | nb | 13.45/14.05, 11.92/12.72, 11.69/12.87 | 11.28/13.79, 8.49/11.49, 10.8/12.34 | 11.16/11.97, 9.54/9.29, 10.32/11.74 |

Means of the three runs (write/read): 98 SE buf 3.29/13.23, 3.61/12.67,
2.91/11.77; 98 SE nb 7.93/9.67, 9.34/10.71, 8.19/9.54; ME buf
2.37/7.91, 2.13/7.82, 2.21/6.75; ME nb 12.35/13.21, 10.19/12.54,
10.34/11.0 (baseline, counters off, counters on in that order).

Did the READ change regress (counters off against the baseline)? Not on 98 SE: unbuffered
figures are 18 percent higher for writes and 11 percent higher for reads,
buffered figures within 10 percent. On ME the buffered figures match
(writes 10 percent lower, reads 1 percent lower, inside the spread of the
runs) but every unbuffered figure with the counters off is below the baseline run of the same
number: writes 16, 29 and 8 percent lower (10.2 against 12.4 MB/s on
average, 18 percent lower), reads 12.5 against 13.2 (5 percent lower).
The baseline and counters-off write ranges do not overlap, and the earlier reading at 6f7d679d
showed the same ME shortfall against cb821e71 in all three runs, so the
ME unbuffered write shortfall is repeatable on the ME emulator (6 runs of
6 over two readings). It is not explained: 98 SE moves the other way, and
code inspection establishes only that the off build skips the READ
payload pre-clear of the baseline. Its other changes (requests and slots
larger by the counter fields, switch checks on the I/O path) were not
measured, so the net per-I/O work, of WRITE above all, against the
baseline is not established. The maintainers' laptop reading decides
whether the shortfall is real on hardware.

Do the counters cost anything (counters on against counters off)? In this emulator
unbuffered 98 SE figures are 11 to 12 percent lower with the
switch on (that the counters ran is not shown, see above), unbuffered ME reads 12 percent lower and ME writes level,
buffered figures between 19 percent lower (98 SE writes) and 3 percent
higher. The ranges with the counters on and off overlap in every column, so these
readings do not separate the cost from the run-to-run spread, and they
give no bound on it. A clock read is more expensive in the emulator than
on hardware. The cost is the reason the counters are off by default; the
laptop run with the counters off and on measures the cost that matters.
An emulator ratio is not a hardware speed.

## Task 5.9: the readings at head b9ff4466, counters off, on the shipped images

These readings are the counters-off set of the previous section (counters off, the same 0.1.1.0 rig package
with the new images swapped in, the same legs, the same remote QEMU host)
rerun on the images of head b9ff4466: an isochronous or control IN
that reports more bytes than asked is refused, a quiet point after a
shutdown notification is published with the disk still bound, and with
the counters off the storage image sets up no route and merges nothing.
The section that follows reads the images that replaced them.

Package SHA-256 `ee26163d7cf0aab750136c67a180d1a6e0bb88292154916f0e3f68f4a0200bb0`.
Ordinary images: x86 rdcuas.sys
`c2d345bf44b3a053b870d40c1baeab3ef4d5c001e75dc825e7e1c6cc1c9c76d0`,
rdcuasio.pdr `0defb4f12512819d5f578ced6f21b85f8a8e751cd8253e3e410b8a0775c4ac44`,
x86 rdcumsc.sys `b51f7edad4ab5fd2a8d4d1eabadc2248c9bab49df6fa9e4619595013094e48c8`,
rdcumsio.pdr `e976feb8cebde43fb8c5a9fe64508ec8dffe312cf7e317859cce03d862289547`,
x64 rdcuas.sys `47103c0f70225aabcc6da6a31d892e695517d5e7bd0e3452abc47f327edd3d26`.

All 12 workload runs passed with no errors, no verify differences and no
UASLOAD failure. Both overall job verdicts are failures, as in the earlier
readings, and neither comes from a workload run: the 98 SE job failed at the
step host limit, with poweroff unconfirmed; the ME job failed its screen
check although it completed the post-load copy and powered off by guest
shutdown, because the two screens flagged outside a run are the benign
"New Hardware Found: USB Attached SCSI Storage (RDC)" dialog of the
driver install. The readings ran with the counters off, so they prove
nothing about the performance snapshots, the shutdown snapshot
included. Every figure is write/read in MB/s, runs 1 to 3.

| System | Mode | b9ff4466 (counters off) | mean |
| --- | --- | --- | --- |
| 98 SE | buf | 5.77/12.56, 3.88/17.49, 4.41/19.28 | 4.69/16.44 |
| 98 SE | nb | 10.89/10.78, 11.98/13.84, 12.75/14.46 | 11.87/13.03 |
| ME | buf | 2.66/9.45, 3.61/9.27, 2.91/9.1 | 3.06/9.27 |
| ME | nb | 15.15/15.46, 14.96/15.87, 15.57/16.84 | 15.23/16.06 |

Every mean is above the baseline, counters-off and counters-on means of the previous section,
including the ME unbuffered writes (15.2 against 12.4 for the baseline and 10.2 for
the counters-off reading). This reading ran alone, at another time on the shared host, with no
baseline beside it, so it is not a comparison with the baseline: it shows that the
shipped images pass the same load on both systems and that the ME
unbuffered write shortfall of the readings at 03659714 and 6f7d679d did not appear here.
That shortfall stays unexplained; the laptop reading decides. The counters
were off in this reading, so it says nothing about their cost. An emulator
ratio is not a hardware speed.

## Task 5.9: the readings at head a549bf74, counters off, on the shipped images

These readings are the counters-off set again (counters off, the same 0.1.1.0 rig
package with the new images swapped in, the same legs, the same remote
QEMU host) on the images of head a549bf74: a control IN that
reports more bytes than asked is refused whether the stack called it a
success or a short transfer, and none of its bytes is returned; with the
counters on, the shutdown notification and a late completion wake the
executor, and a failed late-completion (settle) snapshot write after the
notification stays due.
The disk read and write path is the one of head b9ff4466. These are the
images the speed kit carries.

Package SHA-256 `e7fbf16b10f79f1af1151d0c4a74ce9b63f4ddeec4841a7424e321fdaa2d5f5c`.
Ordinary images: x86 rdcuas.sys
`32d05af57e27bc7664342a4285f9cc7934f23891ab7e1fd726e1a425b37d8917`,
rdcuasio.pdr `0defb4f12512819d5f578ced6f21b85f8a8e751cd8253e3e410b8a0775c4ac44`,
x86 rdcumsc.sys `b52fb8b3d67f09083ffc588dcb029545060ea8e4490401169f32c4c1c6ecbf1f`,
rdcumsio.pdr `e976feb8cebde43fb8c5a9fe64508ec8dffe312cf7e317859cce03d862289547`,
x64 rdcuas.sys `e89e7cbfdcf4e9babd4e91454c06583a99c304920e25e8f86ca85fc496a97a89`.
The two .pdr images are unchanged since head b9ff4466.

The first ME job stopped in the stock ME boot that installs the package,
with no USB storage device attached,
with the Windows exception 0E : 016F : BFF62170; the same exception at
the same address was seen earlier in a stock ME boot with no RDC driver
in use (the rdc-usb-windows testing record
installer-function-driver-copy-stage.md). The ME leg was rerun
once and the rerun's figures are below.

All 12 workload runs passed with no errors, no verify differences and no
UASLOAD failure. Both overall job verdicts are failures, and neither
comes from a workload run: the 98 SE job failed at the step host limit,
with poweroff unconfirmed; the rerun ME job failed its screen check
although it completed the 3 MB post-load copy and compare and powered
off by guest shutdown, because the one screen flagged outside a run is
the benign "New Hardware Found: USB Attached SCSI Storage (RDC)" dialog
of the driver install. The readings ran with the counters off, so they
prove nothing about the performance snapshots, the shutdown snapshot
included. Every figure is write/read in MB/s, runs 1 to 3.

| System | Mode | a549bf74 (counters off) | mean |
| --- | --- | --- | --- |
| 98 SE | buf | 4.65/13.19, 3.42/16.91, 3.61/18.22 | 3.89/16.11 |
| 98 SE | nb | 10.84/12.97, 11.07/12.69, 11.93/13.7 | 11.28/13.12 |
| ME | buf | 3.06/9.63, 2.97/9.48, 3.54/8.76 | 3.19/9.29 |
| ME | nb | 14.16/15.2, 15.24/16.63, 15.61/16.82 | 15.0/16.22 |

The figures are close to those at head b9ff4466 (98 SE unbuffered
11.28/13.12 against 11.87/13.03, ME unbuffered 15.0/16.22 against
15.23/16.06), as expected when the disk path did not change; like the reading at b9ff4466,
this reading ran alone with no baseline beside it, so it is not a
comparison with the baseline. An emulator ratio is not a hardware speed.

## Task 5.9: counters on at package ba7492f4, snapshot read back from the disks

This reading ran the 98 SE job (sj-load) and the ME job (sj-load-me) on
the same remote QEMU host as the earlier readings with the counters on
(RdcUsbUasPerf 1 written at install), the package
ba7492f47d2ab90db28b8d41476371550d164f3bc7d6985bf036b64322b74bdc
(rdcuas.sys e25895f9bf39e902ee4c0aa8e5f7f3425f78176b580f9e7c35c63ace0f7819bf,
rdcuasio.pdr 0defb4f12512819d5f578ced6f21b85f8a8e751cd8253e3e410b8a0775c4ac44),
QEMU 5d6a4007f96250f7e67b12e535e79aca4efb2714fd206dd3dd4006557ebe95f0,
256 MB RAM, 1 vCPU, 400 MB load, UASLOAD.EXE
f2c8927e3dba2ba627c1918a8c1b5e3e5fa705cd8c39b6bfb42a38ae19e8a49f. After
each leg the system disk was copied, rebased on its base image and read
offline with a registry-file reader (the RdcUsb\UasPerf\Uas key, Line01
to Line36), a scratch tool that is not part of this repository.
Disk files: 98 SE 526f0de27f6ae222ad4dc30ed5a8c198a4b634592948d5ac8beaba0f6aa730ba,
ME 2f97958ba6b70b5eea3d2189e9ce777afcd617f9a6e6ccf1973ae001cd506255.

Workload: the runs of both legs passed (run 1, buffered and unbuffered)
with no errors, no verify differences and no UASLOAD failure.
Write/read in MB/s: 98 SE buffered 4.17/10.46, unbuffered 7.06/8.52;
ME buffered 2.48/8.49, unbuffered 11.38/12.3. Job verdicts: the 98 SE
job failed at the step host limit (1800 s, shorter than the 4200 s of
the earlier readings, the helper stream still active) with poweroff
unconfirmed (powered_off False, no QMP shutdown reason). That guest
stalled in the post-load copy after the compare-back step at 1145 s, never
reached the end-of-run marker or the power-off request, and was stopped by
the host limit; the same post-load copy stall ended every 98 SE
reading from head 6f7d679d on (6f7d679d with ordinary and LogE9 images, the
baseline, 03659714 with the counters off and on, b9ff4466, a549bf74 and
this one) and every 98 SE leg of the 98 SE readings at 64, 256 and 512 KiB above (sections "Task 5.9: 98 SE emulator readings of the taken-over speed work" and "Task 5.9: 98 SE and ME readings at 64 KiB with the review fixes"), while the two
default-size cli runs on 98 SE finished the
copy and powered off. It is the known host limit of this rig, not a
regression of this reading. The ME job powered off by guest shutdown (QMP
guest-shutdown, QEMU exit 0) and its job verdict failed on the screen
check: the passing 3 MB post-load copy and compare was turned into FAIL by
one screen outside a run, which is the New Hardware Found dialog of the
driver install. The ME leg sent 79281 UAS commands and 0 BOT.

Snapshot readback (Seq against the last "ioperf ... seq=N" line in the
debug console):

| System | registry Seq | last console seq | result |
| --- | --- | --- | --- |
| 98 SE | 58 | 58 | equal, but no shutdown began (see below) |
| ME | 64 | 70 | Seq 65 to 70 absent from the recovered registry |

Both disks hold a complete snapshot at their last persisted Seq
(Line01 to Line36, registry open-fail=0 write-fail=0 as of that Seq,
read and write data URBs min=max=1).

98 SE: the guest stalled in the post-load copy and never began
shutdown, so no shutdown notification was sent. Seq 58 is the last
cadence snapshot before the stall and is in the recovered registry.
The equal Seq says nothing about writes made in a shutdown window:
this reading gives no shutdown-write reading on 98 SE.

ME: Seq 65 to 70 are absent from the recovered registry although the
console's last snapshot (seq=70) reports registry open-fail=0 and
write-fail=0. The settle snapshots Seq 65 to 70 were written after the
stop request, a few completions apart and not on the five-second
cadence, and every registry open and value write for Seq 65 to 69 was
counted as a success. The registry calls therefore accepted those writes
and ME did not persist them to its registry file before the guest was
powered off. This is recorded as a platform limit of ME's registry
flush at shutdown, not as a defect of the driver: the last persisted
Seq can trail the console. Seq 70 cannot attest to its own commit,
because the console line is printed before that snapshot's final Seq
write; the count of write failures it reports covers the earlier
snapshots only.

Open finding, ME shutdown time-outs. After the helper's power-off request
on ME, twelve consecutive IOPs to the UAS disk (IOP 37386 to 37397) were
answered with status 1E (time-out), with callback ages of about 1.6 s for
the first ten and then 2.1 s and 2.9 s. They were reads of low LBAs
(0x3f to 0x46 and 0x40). The emulator's UAS command log shows that none
of them reached the device: after the last synchronize-cache it records
three inquiries, a read-capacity and a read of LBA 0, which looks like a
re-probe of the unit. During the first ten the I/O executor was idle
(its turns held no requests), so the snapshot writes did not cause them;
the last two ages match the two long executor turns (counters on only;
the control below has no such trace). Control reading:
the same ME job with the same package, images and emulator but the
counters off (no RdcUsbUasPerf value, so no snapshots, no registry
writes) and the debug log on. It ran three load runs, not one, and ended
in the same power-off by guest shutdown (QMP guest-shutdown, QEMU exit 0)
with the same job verdict, failed on the New Hardware Found screen.
Twelve IOPs (111733 to 111744) were again answered with status 1E, about
25 s after the power-off request as in the counters-on reading, with callback ages of about
1.6 s for the first ten, then 2.2 s and 2.9 s. So the time-outs do not
depend on the counters or on the snapshot writes. the control ran the same
package, so where they come from, and whether an earlier build had
them, stays open: it may be a behaviour of the ME shutdown in this
emulator or of the driver at shutdown. In both legs the post-load
copy and compare had already passed when the power-off request came. Package
ba7492f47d2ab90db28b8d41476371550d164f3bc7d6985bf036b64322b74bdc,
rdcuas.sys e25895f9bf39e902ee4c0aa8e5f7f3425f78176b580f9e7c35c63ace0f7819bf,
rdcuasio.pdr 0defb4f12512819d5f578ced6f21b85f8a8e751cd8253e3e410b8a0775c4ac44,
QEMU 5d6a4007f96250f7e67b12e535e79aca4efb2714fd206dd3dd4006557ebe95f0, ME base
4578c938fb42e9732727039984d4c86ac80d044517e2d1b5afd4a5787749b7b2, UASLOAD.EXE
f2c8927e3dba2ba627c1918a8c1b5e3e5fa705cd8c39b6bfb42a38ae19e8a49f.

Snapshot values (98 SE / ME): read pieces 13414 / 14932, write pieces
29134 / 64314, hops-per-piece thousandths 2746 / 2505, adapter runs
43159 / 81928, max-slots 3 / 3, retry busy10=0 and retry10=0 on both.
