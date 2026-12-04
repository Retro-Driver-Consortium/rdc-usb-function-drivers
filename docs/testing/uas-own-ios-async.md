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
cba1 and cba2 failed in the queue on box3 with no evidence (INFRA) and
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

Default size, cli. Windows 98 SE cdd1 and cdd2 passed the whole job. On
Windows ME, cde1 and cde2 passed all six rows and the 3 MB copy
check, but the rig recorded STEP 8 FAIL for both because of error
screens outside a run (three in cde1, one in cde2) at 590 to 650 s, before
the load began. They are judged to be the plug dialog (popup-only); the
rows and the copy passed. The runs cld1, cld2, cle1 and cle2 failed in the
queue on box3 with no evidence.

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
