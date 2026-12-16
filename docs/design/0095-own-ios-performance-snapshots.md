# 0095. Own-IOS performance snapshots

The maintainers directed cumulative class-side counters in both x86
images for the Windows 98 SE and ME throughput investigation. The UAS
image owns the UasPerf\Uas subkey and the storage image owns
UasPerf\Storage. Both read RdcUsbUasPerf from the shared RdcUsb key when
the native IOS side starts. The maintainers decided that collection is
off by default. Only a nonzero four-byte REG_DWORD or REG_BINARY
enables it. A missing, invalid or unreadable value leaves it off.
With the switch off the startup lookup is the only registry access
for performance data. Each hook reads one flag and returns. The
storage image sets up no route for a legacy command and merges no
asynchronous piece's counts. Events, pieces, URB legs and phase hooks
take no timing lock, read no clock and do no interlocked counting. They
publish no snapshots and start no timing heartbeat, including in the
LogE9 build. Existing snapshots remain in the registry. The IOS
continuation timer and ordinary driver logging still serve the driver.

The UAS, mapper lab, storage and Realtek card reader INFs
overwrite the switch with a four-byte binary zero on each installation
or update. Updating from a test kit that set 1 therefore turns
collection off. To turn it on, or to keep it on after installing or
updating, set RdcUsbUasPerf to 1 again under
HKLM\SYSTEM\CurrentControlSet\Services\RdcUsb and restart Windows.

Count a read or write piece once at dispatch and add its requested
bytes. Count the shared IOS and adapter turns where they happen,
including productive worker and deferred turns. Sample the existing
IOS phases at their existing boundaries. A command can use several
data URBs. Identify the data leg at its source and use the class
adapter's call down, IRP completion and DPC timestamps. Count actual
class URBs and leave HCD splits unavailable. Keep tick sums in 64
bits and convert when preparing a snapshot.

Two phases measure the time between requests (roadmap task 5.9, first
stage). `idle` runs from one async disk piece's engine completion to the
next piece's submit to the unit core on the same unit, at every piece
boundary, so across IOPs too (`g` is its subset inside one IOP). A piece
refused at submit keeps the gap for its retry. `ios-turn` runs from a
timed READ or WRITE IOP's callback on a unit to the acceptance of that
unit's next such IOP. An IOP published before the previous one reached
its callback takes no turn. Each stamp is taken once. Gaps of 100 ms or
more are the workload's idle time and are left out. The callback stamp
is handed over without the side lock, because the request routine does
not take it; a callback in that window can cost one `ios-turn` sample.
The snapshot had 38 lines with these two. It now has 40 and Version 2: the added `stack` and `stack-samples` lines hold, for each chain (inline retire, adapter DPC, direct request, inline IOS turn), the largest number of bytes from the chain's top to the adapter's send and the sample count; both are zero unless a VMM host sampled (record 0089, section 18.3).

Use the WDM executor's passive log service to copy changed counters
under the timing lock and to write and log the snapshot after releasing
that lock. Allow one active snapshot per five seconds and an idle
snapshot about two seconds after the last piece. The last executor
flushes pending counters when it stops. The first executor after a
period without one starts a fresh cadence. Totals and sequence numbers
are cumulative for the image, across device removal and re-addition.
When another executor remains active, it keeps the image's cadence.
Ordinary IOS shutdown and restart notifications wake the passive
executor to publish a snapshot even when requests or executors remain.
The critical-shutdown notification only sets a lock-free flag. It does
not wake the executor, which, if an executor is still bound, reads it
on its next turn (the idle wait is at most 100 ms). With the counters
off the notification still makes that one interlocked store and does
nothing else: no snapshot is collected, timed or written. A late
completion wakes the executor again, and a settle snapshot is due
when no piece is outstanding. These snapshots
bypass the five-second interval. The final snapshot waits for all
executors and pieces to drain. A failed stop flush, late-completion
settle write or final write is due again on the executor's next timed
turn. Passive unload can also retry a due final write. Three failed
snapshot writes after the stop request, counted across all three
kinds, end snapshot writes for that image run, including at passive
unload. A successful write does not reset the count. One log line
reports that writes have ended. A zero Seq marks a write in progress,
and a successful write of the final nonzero Seq commits the snapshot.
Passive unload then disables collection. Host tests exercise these
writes with an executor still bound, with late completions, and with
failed commits. On Windows ME a guest reading
found that the registry calls for Seq 65 to 69, written in the shutdown
window, were accepted (no write failure counted) but those snapshots
were not in the registry file afterwards. Seq 70 was absent too, and
its console line comes before its own final commit. So the last
persisted Seq can trail the last snapshot the console shows (testing
record, the counters-on reading at package ba7492f4). On Windows 98
SE whether a write after the shutdown notification reaches the registry
file is still unverified.
Starting the service again in the same image resets cadence and stop
state and keeps cumulative totals.

The timing lock protects the cumulative counts, cadence, legacy
heartbeat window and snapshot copy. The device lock protects the
per-request route updates shared by the senders and the DPC.
Interrupts-off kick and relay writers use interlocked increments. The side's lock may precede the
timing lock in the piece, retry and phase paths. The adapter's DPC
updates the route under its device lock and releases it before recording
the cumulative leg sample. It records its turn before making DPC drain
visible, taking the timing lock under the device lock for that count.
The executor calls the snapshot service outside its host lock. The timing lock is a leaf,
released before log, registry, class or side calls. Pending interlocked
occurrences are folded into the cumulative counts under the timing lock
before a copy.

With collection on, each counted event, piece, leg and timing sample
takes WhIoLock, except that the interrupts-off event writers use
interlocked increments. Several KeQueryPerformanceCounter calls per
piece measure its phases. During I/O the snapshot rewrites about 38
HKLM values every five seconds on the executor thread that also serves
work-routed I/O. The cost of flushing SYSTEM.DAT during normal
operation on Windows 98 and ME was not measured.

The image service starts before IOS disks are published and finishes
after device and executor drain. A legacy storage command contributes an
engine interval only if the adapter recorded a call down. A protocol
URB can establish that boundary even if the command never reaches a
data URB. The legacy async piece flag and disk snapshot tracking are
independent.

Exercise event accounting, bounded decimal lines, timing disable,
clock arithmetic and the active, idle and stop decisions in host
tests, including altered copies. Check imports of both x86 images and
the PDRs. The laptop comparison and registry capture require a guest
or a machine running the kit.

## Why these counters, and what xHCI98 does

A real laptop reading with a UAS kit is far below xHCI98's on the same
bridge, and the source comparison could not assign the gap. The counters
separate the candidates: copies and clears (the shared-reserve READ no
longer clears its payload before submit, section 15 of record 0089), DPC
hops per piece, the time from URB send to its IRP completion (interrupt
delivery and moderation sit there), and the adapter's delay from IRP
completion to its DPC. The HCD's interrupt mode, its moderation readback,
TD splits and bounce copies are the HCD's, not this layer's: the dump says
"hcd-split n/a", and the interrupt mode and moderation come from the USB
Tree report taken beside it.

xHCI98: it hands the SRB's own MDL to the data URB (no UAS-layer copy or
clear), reuses per-slot IRPs and URBs, completes the SRB from the URB
completion itself (no separate UAS adapter DPC or timer on the normal
path), and ships an interrupt moderation of 160 x 250 ns. This layer keeps
its copy for the buffer-lifetime reasons of record 0089 section 13 and
section 15, and counts the extra hops instead of removing them.

Readings of the phases with the inline turn of record 0089 section 17 are
in the testing record uas-98me-speed-stage2: hops per piece, `d`, `x`,
`send-irp` and `irp-dpc` on the parent and the candidate, on ME and 98 SE.
They are emulator readings; no hardware times exist yet.

## UAS measurement build

The requested UAS comparison keeps the existing IOS phases and adds
command, data and status URB measurements. Record the call-down stamp,
the completion-routine entry stamp and the stamp just before retiring
the slot. Keep totals in ticks and the latest complete triple of each
kind. The adapter captures the status IRP stamp and the engine selects
it only after decoding a final status IU. The first URB attributable
to the next command on the same LUN closes the gap. A shared streamless
status read can answer any tag and carries no command ownership.

Use the processor timestamp counter on x86 UAS, as on the bus side.
Check for the instruction before using it on older processors. Use the
performance counter at startup to calibrate the frequency and report
the average cost of a batch of timestamp reads. The startup work runs
only when the existing registry switch enables collection. The normal
driver clock and the storage image's counter clock keep their roles.

The host checks cover the timing endpoints, classification, disabled
collection, gap limits and publication. A machine reading is needed
for the calibration cost and the comparison with bus-side stamps.

## Own-IOS calldown preamble

The section 4 review of the HCD ranking proposes measuring the work
before the first async pop. The DONE phase starts at async completion
and ends before IsComplete. The ingress phase starts at acceptance
and ends just before IsTake. A calldown preamble can contribute to
either phase. The payload copy is measured separately.

In the UAS image, use the existing timing switch and clock to take one
preamble sample for each timed own-IOS calldown turn, including turns
with no disk piece. Split the time into initial registration (including
the side lock, raw scan and generation wake), initial watchdog scan,
the stopped-request pop and answer loop, and the remaining time through
the side lock and dispatch flag before the first async pop. Stamp the
actual KeSetTimer call within the initial scan. Its time is included in
the scan, and cancellation and later scans have no timer-set sample.
Record the split after dispatch so its timing lock stays out of the
measured preamble. Collection disabled takes no extra clock reading.

Tag each sample at the turn's caller as inline completion, queued DPC
(including relay and timer continuation), or direct request. Each kind
has six accumulators. The phase lines give tick sums, means per timed
turn of that kind and maxima. Timer-set gives the count of actual
re-arms and the mean over all timed turns of its kind.

For an inline completion turn whose first dispatch action pops a DONE
that was stamped at or before calldown entry, use that DONE's TraceDone
and the existing DONE end stamp to pair the spans. Report inline entry
(TraceDone to calldown entry), preamble, async pop (preamble end to the
DONE end stamp), and the paired DONE total. Subtract the paired preamble
total from the paired DONE total to get entry plus async pop, or subtract
entry as well to isolate the pop. Other DONEs still contribute to the
existing d phase. Keeping the paired counts explicit avoids subtracting
means from different populations.

The UAS snapshot is Version 5. Line01 through Line48 retain their
formats. Line49 through Line54 give the inline completion preamble, and
Line55 gives the total timed turns, command URB samples, combined read
plus write pieces, and the image-wide turns per command URB sample.
Line56 through Line61 give the DPC preamble. Line62 through Line67 give
the direct request preamble. Line68 through Line71 give the four paired
inline DONE spans, in the order above.

Host checks cover the turn boundaries and kind, disabled collection
with a nonzero fixture clock, timer qualification, paired DONE
arithmetic and publication, including altered copies. Build the default
counter-capable UAS image and check its imports.
The size of each contribution on Windows 98 SE needs a machine reading.
