# UAS speed on Windows 98 SE: host-path changes, host readings

Record 0089, section 18 (the tick clock, the calldown turn from the request routine, the completion-routine retire). These are build-host readings with fakes of the kernel, the bus and the I/O Supervisor; they say nothing about speed or about Windows 98 behaviour, which only a real machine can show (section 18.4). Single readings.

## What was run

Each suite builds every leg and then its altered copies, each of which must fail.

| Suite | Covers | Result |
| --- | --- | --- |
| `scripts/test-urbad.ps1` | the tick conversion and software carry against a 64-bit reference (including increments 10000, 100000, 156001, 156250 and 10001, two low-word wraps, repeated and stale samples, and gaps of 2^31 and 2^31 - 1 ticks), interleaved readers that count a wrap once and discard a stale pre-wrap sample, continuous x86 clock readings across the wrap with poisoned kernel high words, the x86 interrupt mask and flag restore source checks, and the full count on amd64; no interrupt-time read on the 64 KiB stream path with the macro on; the inline retire: opt-in, DISPATCH_LEVEL only, idle and ordered DPC, in-submit and cancel races, one slot per entry, cross-slot submit and cancel, cross-binding answers queued during pipe cancel and unbind drains, release of the inline guard and drain count, IF clear, 32 consecutive inline retires followed by a bounded DPC and its pause timer, rundown, both macro values, synthetic stack maxima and sample counts | exit 0, every altered copy caught |
| `scripts/test-msis.ps1` | the request routine with Direct: idle gate, running, reserved and paused gates, stopped and untimed paths, side lock owned, answer outside a turn, budget exhaustion, turn depth one over fifty callback-driven pieces, earlier DONEs kept | exit 0, every altered copy caught |
| `scripts/test-mswd.ps1` | source checks of `rdcumsiv.c`: IvNow on the shared clock, the gate taken with interrupts masked, the refusal rules, the IRQL raised only inside the masked interval and only in mode 2, the lock-owned counter | exit 0, every altered copy caught |
| `scripts/test-uasfe.ps1`, `scripts/test-uas.ps1` | the build opt-in reaches only NTKERN own-IOS bindings, with the WINWDM, mapper and NT paths covered | exit 0 |
| `scripts/check-text.ps1`, `scripts/check-imports.ps1` | text rules; imports of both images against the Windows 98 lists (KeTickCount and KeQueryTimeIncrement added) | exit 0 |

The default UAS build, `-InlineRetire`, `-InlineRetire -DirectRequest` and
`-InlineRetire -DirectRaise` were built on x86 and amd64 along with the default storage image. Each
build returned zero with no warnings and passed the import check. The
default builds' AwSlotDone instruction bytes match the preceding source
built with inline retirement disabled, on x86 and amd64. The stack probes are in every x86 image and run only while the counters are on, so AwDpcRun and AwSend changed in the default build.

The stack probe fixture feeds synthetic ESP values, so the figures it prints are the fixture's inputs, not stack readings; it checks the recording (maximum and sample count per chain, reset). The compiled-out
leg recorded zero inline samples and delivered that send in the DPC.
Restarting the performance service cleared the stack maxima and counts.

## Not read

For this change the Windows 98 SE and ME throughput, clock step, stack use and lower-stack completion context are still to be read. Section 18.4 lists the variants to read on a real machine.

Build the four pack variants with `scripts/build-uasfe.ps1` and a
separate `-Out` for each. Use the default build for A with counters and
`-InlineRetire` for B with counters. Add `-NoPerf` to each for the
corresponding counters-off pack. In the counters-on packs set
`RdcUsbUasPerf` to 1 after installation and restart. The installation
leaves the switch off by default.

The Version 3 UAS snapshot adds the calibrated TSC frequency in
`clock` and the average cost of 128 startup stamp reads in
`stamp-avg-ticks`. Multiply ticks by 1,000,000 and divide by `hz` for
microseconds. Each URB kind
has cumulative send-to-IRP and IRP-to-retire tick totals, a sample
count, an inline count and the latest absolute stamp triple. Separate
kinds' latest triples can come from different commands. Collection
requires a usable TSC calibration. The
`completion-to-next-submit` line counts gaps below 100 ms on the same
LUN. It starts at the final status IRP's completion entry and ends at
the first attributable URB send of the next command admitted after the
previous command retires. A shared streamless status read has no
command ownership until its IU supplies a tag.

A non-invariant TSC on older CPUs can skew the stamps when speed stepping changes its rate.

The UAS and URB adapter host suites both exited 0 and caught their
altered copies. All four pack builds exited 0 and passed the import
checks. The x86 counters-on images contain the TSC read. The
counters-off images omit it. Calibration cost, bus-side alignment and
throughput still need a Windows 98 SE reading.

## Calldown preamble snapshot

Version 5 of the UAS snapshot retains Line01 through Line48 and gives
six preamble lines for each kind of calldown turn. Line49 through
Line54 are inline completion, Line56 through Line61 are queued DPC
(including relay and timer continuation), and Line62 through Line67
are direct request. Each line gives a sample count, tick sum, mean over
timed turns of that kind, and maximum. The `clock` line gives the units
and frequency. Convert sums with the clock frequency before computing
microsecond means.

Registration covers the first raw registration, including the scan
and wake-generation lookup. Watch covers the first watchdog scan,
including any timer re-arm. Timer-set samples only its `KeSetTimer`
calls, so its count can be lower than the number of turns. Stopped-pop
covers the stopped-request pop and answer loop. Rest covers time
outside those spans through the first dispatch lock and dispatch flag.
Register, watch, stopped-pop and rest add to the total.

Line55 gives all timed turns, sampled command URBs, combined read
plus write pieces, and turns per sampled command URB scaled by 1,000.
Line02 and Line03 give the separate piece counts. The ratio can include
unrelated wakeups and batched turns.

Line68 through Line71 report `inline-d entry`, `inline-d preamble`,
`inline-d async-pop` and `inline-d total`. The four lines share one
sample population. An inline completion turn contributes when its
first dispatch action pops a DONE whose TraceDone stamp was taken at
or before calldown entry. Entry ends at that calldown entry. The
preamble ends just before the first async pop. The async-pop span ends
at the same stamp as `d`, before IsComplete and the payload copy.
Subtract the paired preamble sum from the paired total sum to get
entry plus async-pop time on those samples. The async-pop line gives
the remainder after also subtracting entry. The aggregate `d` can
include other completions. The ingress phase `in` can include relay
delay between IOP acceptance and the start of the DPC preamble.

The IOS fixture exercises turn boundaries, watchdog re-arm and
cancellation, the inline stamps against the existing DONE stamps, and
disabled collection with a nonzero clock. The adapter fixture checks
the registry lines and the image-wide command denominator. Its paired
DONE sample gives 7 ticks of entry, 50 ticks of preamble and 4 ticks
of async pop, for 61 ticks total. The other inline sample contributes
to its turn's preamble bucket only.

The build-host runs used MSVC 6.0, Open Watcom 2 and, for the suites
with an amd64 leg, WDK 7.1.

| Suite | Exit | Altered copies |
| --- | --- | --- |
| `scripts/test-msis.ps1` | 0 | 276 of 276 caught, including the missing perf guard and the lost inline entry |
| `scripts/test-urbad.ps1` | 0 | 102 of 102 adapter, 226 of 226 kernel, 15 of 15 Bulk-Only and 17 of 17 MIDI copies caught, including the swapped inline and DPC buckets |
| `scripts/test-uas.ps1` | 0 | 196 of 196 engine and 36 of 36 decision copies caught on each compiler, and 66 of 66 front-end copies caught |
| `scripts/test-msxp.ps1` | 0 on both runs | 183 of 183 caught on each run |
| `scripts/test-rtsx.ps1` | 0 on both runs | 32 of 32 caught on each run |
| `scripts/test-contract.ps1` | 0 on retry | 216 of 216 caught on each compiler, 15 header compiles passed and all five planted clashes were caught |

The first contract run exited 1. It lacked the NT 4.0 DDK headers
and PowerShell wrapped the Watcom clash diagnostic. The retry used
the pinned public DDK headers and wider log output.

The default variant A build with the counters compiled in exited 0.
The x86 image passed the Windows 98 first edition and Second Edition
import checks, the amd64 image passed its import check, and the PDR
passed its LE checks. The installation leaves `RdcUsbUasPerf` off by
default. A Windows 98 SE run is still needed to measure the inline
entry, preamble and async pop and to attribute the earlier 52 us
reading of `d`.

### Idle watchdog and start policy (record 0104)

On the build host, the IOS side suite (`scripts/test-msis.ps1`) passed
with MSVC 6.0, Open Watcom 2 and WDK 7.1, including the MSVC and Watcom
preamble counter builds. The fake one-shot was programmed once for
forty single-in-flight commands. The tests also read late DONE, the
eight-action continuation, earlier and wrapped deadlines, normal and
missed expiry, timeout, removal and stopped ingress. All 286 altered
copies were caught, including idle cancel, skipping a due action in the
final scan, omitting the final scan, dropping the continuation, ignoring
an earlier deadline and retaining an overdue due time while idle. The
UAS front end suite (`scripts/test-uasfe.ps1`) passed and caught all
325 altered copies. Its policy cases observed one answer or refusal log
per start. The storage front end suite (`scripts/test-mswd.ps1`) and the
URB adapter and UAS core host suites (`scripts/test-urbad.ps1 -NoMutants`
and `scripts/test-uas.ps1 -NoMutants`) passed. The adapter fixture read
streams QUERY acceptance and fallback on refusal. These were build-host
readings.

Guest readings of the two candidate packages (emulator, single; the table
and the failures are in rdc-usb-windows `docs/testing/uas-per-command-readings.md`):
Windows 98 SE, the UAS driver on rdc-usb-windows's xHCI driver, hot-plug,
copy and compare, Safely Remove and controller restart, with the map pump
off: pass; with it on: pass on the rerun. The 30-minute load with a forced
detach, the interrupted I/O, the replug and the compare passed on both
candidates (the pump-on leg passed in full; the Bulk-Only half of the
pump-off leg stopped at rdc-usb-windows issue 0103). The same hot-plug,
copy, Safely Remove and restart reading on Windows XP passes on both
candidates, as does the 30-minute load there; the inbox XP EHCI stack with
the UAS disk (the foreign-stack policy) passes, the surprise removal on
Windows ME passes on both, and standby with the mounted UAS disk passes on
Windows XP (S3 entered and left, the disk read after, still bound); the
Windows 2000 non-ACPI profile with the UAS disk passes on both (the UAS
binding and a fresh read; standby and hibernation are not served there). The stalled-device reading of section 5 has a rig (a
block backend held by the host): on the installed 0.1.8.0 and on both
candidates a read held that way does not return after the release. The
driver answers the held read and the ones behind it with IORS_TIME_OUT about
20 s after it was issued and the disk is read again after the device reset,
and the emulated limit holds nothing by then, so the hang is above the
driver (Windows 98 SE's I/O supervisor and file system with the timed-out
read) and is the same with and without the candidates. It is recorded as a known
limitation with no regression from the candidates (as on 0.1.8.0), and is
cross-referenced to rdc-usb-windows issue 0103, whose lane is checking the
shared I/O supervisor and file system path after a timeout. Windows 98 SE and ME
standby could not be read (QEMU does not enter the S1 state those systems
ask for; the UAS disk read before and after the sleep call), and the
Bulk-Only readings are not read here.
