# UAS speed on Windows 98 SE and ME, first stage: where a request's time goes

Roadmap task 5.9 of rdc-usb-windows (issue 0079), first stage as the
maintainers set it (maintainers: "measure first, then fix"): split the
per-request cost between the payload copies and the timer-paced
continuation, and measure the gap between one command's completion and
the next command's submission. Records 0093 to 0095 describe the path and
its counters.

## What was changed to measure it

The snapshots of record 0095 sampled `g` (engine completion to the next
submit) only between pieces of one IOP. A 64 KiB request is one IOP of
one piece, so the gap between requests was not measured. Commit 2458f055
adds two phases, `idle` (every piece boundary on a unit, across IOPs) and
`ios-turn` (a timed READ or WRITE callback to the unit's next such IOP),
record 0095. Host checks: `test-msis` (perf legs 2841 checks each, 258 of
258 altered copies caught) and `test-urbad` (102 of 102 caught) exit 0;
the side's new case does not build on the parent commit.

## Path at 0.1.4.0, read from the code

- One payload copy, not two. The bridge copy went in 0.1.3.0 (record 0089,
  section 15): the data URB carries the side block, so a WRITE is copied
  once from the IOS buffer into the side block (in `p`) and a READ once
  from the side block into the IOS buffer (`s`). Record 0093's table
  describes 0.1.3.0.
- The continuation timer is armed only when a calldown turn ends on its
  budget of 8 items. Every snapshot below and every earlier one in the
  testing record [uas-own-ios-async.md](uas-own-ios-async.md) shows
  `continue arms=0 expires=0`: at depth one it does not run.
- On a streamed SuperSpeed device the engine posts the status, data and
  command URBs together, as xHCI98 does.
- Per piece, two deferred calls lie between the last URB's completion and
  the next submit: the adapter's DPC (`irp-dpc`, summed over the piece's
  URBs) and the side's calldown DPC (`d`).
- IOS hands one IOP at a time: the calldown turns at depth one are 99.9
  percent of all turns in the earlier readings.

xHCI98: it maps the caller's MDL for the data URB (no copy), completes the
SCSI request from the URB completion itself (no extra deferred call) and
starts the next queued command from that context; its IOS, mapper and
file system layers above are Microsoft's (record 0093).

## The cost of the copy on a current processor

A 64 KiB `rep movsd` copy (the driver's `RdcuMemCopy`), built with MSVC 6
on the build host, from a cold source rotating over 256 MiB: 2.0 us into a
warm destination and 3.0 us into a cold one. At the 0.1.4.0 laptop rate of
about 140 MB/s a 64 KiB request takes about 470 us, so the one copy is
about 1 percent of it on such a processor; on a slower laptop processor a
few percent. The emulator's `s` and `p` overstate it, because TCG runs the
guest's copy instruction by instruction.

## Emulator reading

QEMU (TCG, one processor, 256 MB) on the third remote host, the StoreJet
UAS model on the xHCI root port, UASLOAD 400 MB, two runs buffered and
unbuffered with data compare, counters on (the rig's copy of the UAS INF
writes `RdcUsbUasPerf` as 1, because the shipped INF writes 0 at each
installation, record 0095). Baseline: the shipped 0.1.4.0 package
(29744709ae2495c04f8b34c700372b2ce90a14d97bf32e6462b83117b901bb26,
rdcuas.sys f118165f9db1774ed6229ded12e9eccd2ed4f11f9131fbbb7c93a26468acb7d2).
Candidate: the same package with the UAS images of 2458f055 (x86 rdcuas.sys
0cf8cc6eede3ec32d1a1bbdda455bee6511a33f6d8afe75f62a16c173dbd118d, PDR
unchanged 624c460fd39269e9e3f3d09dee39e5858914a90cc93c6df9513af334e4faad33).
QEMU 5d6a4007f96250f7e67b12e535e79aca4efb2714fd206dd3dd4006557ebe95f0,
UASLOAD fa98866151ebccf82785eb461df689cda5bbb14031c5c6b9b4eac232e479fa60.
TCG times are not hardware times; only the shares are read.

Readings (rounds of the rig's queue; each leg two runs, every run PASS with
no errors and no verify differences; the job verdicts failed only on the
rig's known end-of-leg patterns: the 98 SE post-load copy stall at the host
limit and the ME box screen outside a run). Parent: a build of efe70c05 by
the same script as the candidate (x86 rdcuas.sys
311c9672d0275513c04cc14e1004bcff435110b9626234c48463b8db291aad4b). Each cell
is the mean in microseconds per sample over the whole leg, from the
snapshot written after the load (n is the sample count of the candidate).

| Phase | What it covers | ME parent | ME candidate | n (ME) | 98 SE candidate |
| --- | --- | --- | --- | --- | --- |
| x | engine submit to engine completion | 2763 | 2729 | 157571 | 3225 |
| send-irp | data URB sent to its IRP completion | 1537 | 1670 | 157571 | 2167 |
| irp-dpc | IRP completion to the adapter's DPC, summed over the piece's URBs | 617 | 592 | 157571 | 737 |
| submit-send | engine submit to the first URB sent | 217 | 193 | 157571 | 164 |
| dpc-engine | the adapter's last DPC to engine completion | 152 | 130 | 157571 | 136 |
| p | WRITE gather copy and bridge preparation | 366 | 362 | 157571 | 281 |
| s | READ scatter copy | 53 | 51 | 29736 | 75 |
| h | engine completion to the side's DONE | 85 | 79 | 157571 | 90 |
| d | DONE to the calldown DPC taking it | 163 | 148 | 157571 | 259 |
| d-return | scatter end to the IOS callback | 46 | 51 | 74370 | 100 |
| cb | the IOS callback | 39 | 32 | 74370 | 58 |
| in | IOP acceptance to its first calldown | 276 | 204 | 74370 | 306 |
| g | engine completion to next submit, one IOP | 746 | 734 | 83201 | 859 |
| idle | engine completion to next submit, every boundary | - | 1427 | 157260 | 2002 |
| ios-turn | IOS callback to the next READ or WRITE IOP | - | 2043 | 74006 | 1764 |

Unbuffered UASLOAD write and read MB/s, runs 1 and 2: ME parent 9.51/10.78,
10.09/10.24; ME candidate 11.09/11.19, 10.72/11.26; 98 SE candidate
8.19/9.48, 8.36/9.22. Both legs of both images: `continue arms=0
expires=0`, retry and bridge waits 0, one data URB per piece, at most three
URBs in flight. The shipped 0.1.4.0 image under the same rig at an earlier
time gave the same shares except `p` (54 on ME, 113 on 98 SE): a local
build's gather is slower in the emulator than the shipped build's, so only
builds of one script are compared here.

## What it shows

- The timer-paced continuation costs nothing at depth one: it was never
  armed.
- The one payload copy is small on hardware (about 1 percent, above). In
  the emulator `s` is 2 percent and `p` 13 percent of the engine time.
- The gap between requests is large. Per piece the device side (`x`) and
  the gap to the next submit (`idle`) are in about 2 to 1 (ME) and 3 to 2
  (98 SE). Of the gap, the driver's own deferred calls (`d`, and the
  adapter's `irp-dpc` inside `x`) and the side's return and forward work
  are measured; `ios-turn` is time above the driver (IOS, the file system
  and UASLOAD itself, its compares and buffered flushes included) and its
  mean is set by long samples up to the 100 ms limit, so it is not the
  turnaround of a plain sequential reader.
- The counters agree between parent and candidate within the emulator's
  spread; the two new phases cost no visible speed.

So neither candidate the stage named accounts for the gap: on hardware the
copy is about 1 percent and the timer is not used. What is left in the
driver is the deferred calls between a URB's completion and the next
submit (two per piece: the adapter's DPC and the side's calldown DPC) and
the side's work on both sides of the IOS callback.

## Not established

- Hardware times of any phase. The laptop run with the counters on
  (CrystalDiskMark, the `UasPerf` key exported) is what gives them.
- Whether xHCI98's HCD path (interrupt to completion) is shorter than this
  repository's controller driver's on the same laptop.
