# UAS speed on Windows 98 SE and ME, second stage: inline calldown turn

Roadmap task 5.9 of rdc-usb-windows (issue 0079). Second stage: the
candidate runs the side's calldown turn inline in the engine completion's
DPC (record 0089, section 17) instead of queueing a second DPC, and keeps
one payload copy. Parent and candidate are measured on the same emulated
host with the same script, at the same time, counters on
(RdcUsbUasPerf=1), UASLOAD 400 MB, 2 runs, buffered and unbuffered.

- Parent: the previous stage's images (x86 rdcuas.sys 0cf8cc6e..., pdr 624c460f...).
- Candidate: the fixed-up branch images (single-group build of the UAS group).
- Both run the shipped 0.1.4.0 package otherwise.

## Result, Windows ME (full legs, both finished)

Means per sample in microseconds after the second run (emulated processor;
compare phases between the two columns, not with hardware).

| phase | parent | candidate | change |
|---|---|---|---|
| x  (command submit to final completion) | 2793 | 2531 | -9 percent |
| d  (engine done to next calldown turn) | 173 | 113 | -35 percent |
| g  (engine done to next submit, inside an IOP) | 455 | 356 | -22 percent |
| idle (piece boundary across IOPs) | 1529 | 1480 | -3 percent |
| ios-turn (IOS callback to next READ/WRITE) | 2230 | 2298 | +3 percent (tail dominated) |
| send-irp | 1760 | 1567 | -11 percent |
| irp-dpc (3 URBs) | 688 | 646 | -6 percent |
| submit-send | 144 | 130 | -10 percent |
| h  | 54 | 44 | -19 percent |
| p  (WRITE copy) | 63 | 59 | -6 percent |
| s  (READ copy) | 57 | 52 | -9 percent |
| hops per piece | 2.50 | 1.50 | -1.0 |

Candidate counters: inline=157628 of 157628 pieces, continue arms=0
expires=0. Pieces: 29736 read, 127892 write (parent 127889 write).

UASLOAD throughput (MB/s, emulated disk and CPU; write / read):

| mode, run | parent | candidate |
|---|---|---|
| buffered 1 | 1.96 / 7.16 | 1.99 / 8.29 |
| unbuffered 1 | 10.02 / 10.67 | 11.07 / 11.66 |
| buffered 2 | 2.06 / 7.32 | 2.22 / 7.77 |
| unbuffered 2 | 10.31 / 11.49 | 10.33 / 12.91 |

All eight ME runs verified with 0 errors; the ME legs show the known
"uas-load box outside a run" screen (one box screen at the start of step
8, before the first run) and the 3 MB post-load copy passed on both.

Reading: the inline turn removes one deferred hop per piece (2.5 to 1.5)
and cuts `d` by a third and `x` by about a tenth; throughput gains are
from 0 to about 16 percent (mostly reads), of the order of the run-to-run spread of
the emulated disk. The gap between requests (`idle`, `ios-turn`) is
dominated by the IOS hand-off and UASLOAD's own compare/flush, which this
change does not touch. The payload copy stays at about 1 percent of a
request, as measured by a host benchmark of the copy in stage 1 (not a hardware
request time).

## Windows 98 SE

Both 98 SE legs reach the known post-load stall: step 8 ends at the 3000 s
host limit with the helper stream active, so neither verdict is a PASS.
The last counter snapshots (about 1.47 to 1.50 GB read and 1.83 GB written,
the volume of the finished ME runs) are comparable between the two:

| phase | parent | candidate | change |
|---|---|---|---|
| x  | 4499 | 3393 | -25 percent |
| d  | 335 | 198 | -41 percent |
| g  | 805 | 671 | -17 percent |
| idle | 2548 | 2302 | -10 percent |
| ios-turn | 2330 | 2212 | -5 percent |
| send-irp | 3125 | 2201 | -30 percent |
| irp-dpc | 913 | 842 | -8 percent |
| hops per piece | 2.68 | 1.67 | -1.0 |

Candidate: inline=93975 of 93975 pieces, continue arms=0. Throughput is not
available for 98 SE (no completed UASLOAD run table). The stall is the
same on parent and candidate, so it is not caused by the change.

## Rig notes

- Install boot of 98 SE did not power off after the shutdown script
  finished (E0 USBREAD END and E0 POWEROFF seen, guest spinning in
  ring 0); the rig now accepts and stops the emulator for 98 SE as it did for ME.
- A ring-3 fatal exception (0E) in the hub-install wizard of the hubs-retry
  boot ended one ME attempt before the UAS driver was loaded (no debug
  output from the driver); the same boot passed on the rerun.
