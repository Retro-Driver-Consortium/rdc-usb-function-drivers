# Issue 0002. Windows ME read-back mismatch during piece16 UAS stress

**Status** OPEN for 0.1.3.0 as a symptom of the dropped write (issue 0001 area), not as silent corruption. All three known cases follow a reported Disk Write Error in the same pass, and in the one case read with UASDIFF the mismatching bytes are exactly the write the guest never made.

## Observations

In the emulated Windows ME machine, with `RdcUsbUasMaxPieceKB=16` on the UAS
own-IOS path, the UASLOAD data check reported a read-back mismatch in two
runs. Both occurred in buffered mode (run 2 of the leg), in the sequential
read phase after a sequential write:

- ctr2 (control: 0.1.3.0 head 6cba3101 without the fixgap commits), op
  `seq-read`, offset 155189248.
- me4 (merged 0.1.3.0 build 2b170169, ordinary), op `seq-read`, offset
  219152384 (about 219 MB).

Both runs were extremely slow (about 1 MB/s) and the leg stopped at the
host step limit, so the mismatch occurred in a run that was already
degraded. No mismatch was seen in the default-size ME runs (cde1, cde2,
fxm1 to fxm3, nqe1, nqe2: all rows clean) or in about 30 piece16 runs on
Windows 98 SE.

The mismatch is therefore present without the fixgap commits, so it is not
introduced by them.

## Link to a reported write error

Both runs also showed a "Disk Write Error: Unable to write to disk in drive
F:" dialog earlier in the same buffered pass (ctr2 at 2908 s after
seq-write id 169, the read-back mismatch at 3338 s; me4 at 983 s after
seq-write id 235). Both builds lack the lost-IOP fix, whose symptom is a
write the system gives up on after the first-send budget.

The StoreJet model's command log (`qemu-hubs-retry.err`, one line per
command, no timestamps) shows the same thing in both runs. The file
starts at sector 12431 (the writes near sector 8287 are metadata, not file
data), and each of its passes writes every 4 KiB page. The write pass that
carried the error leaves a gap that no other pass has:

| Run | Pass | Unwritten sectors | File offset of the gap | Reported mismatch read (1 MiB) |
|---|---|---|---|---|
| ctr2 | run 2 buffered write | 315671 to 315726 (28 KiB) | 155258880 | 155189248 to 156237823 |
| me4 | run 1 buffered write | 441335 to 441398 (32 KiB) | 219598848 | 219152384 to 220200959 |

All the other write passes in both runs (run 1 and run 2 unbuffered, and
the clean buffered passes) cover every sector of the file. With the file
starting at sector 12431 the gap lies inside the mismatching 1 MiB read in
both runs: in ctr2 at 69632 bytes into the read and 28 KiB long, in me4 at
446464 bytes into the read and 32 KiB long. The mapping of file offset to
sector assumes a contiguous file and has not been checked against the file
system. UASLOAD did not log the bytes in these runs, so which bytes
differed is not known.

Status for now: neither mismatch has been seen without a Disk Write Error
in the same pass, and in both the unwritten gap in the model's write log
lies inside the mismatching read. That is consistent with the dropped
write fixed by the fixgap commits being the cause. The runs read with the
UASDIFF-capable UASLOAD (below) bear this out.

## UASDIFF reading (mdk2)

A third case, with the UASDIFF-capable UASLOAD: mdk2 (control build, ME,
piece16, emulated UAS, run 3 buffered). The "Disk Write Error: Unable to
write to disk in drive F:" dialog appeared at 4127 s, during the buffered
sequential write; the read-back mismatch followed in the same pass at
4505 s (op `seq-read`, offset 114294784, first difference 229376 bytes into
the read, 3072 differing dwords = 12 KiB, neither zero-filled nor the
poison pattern). The leg stopped at the host step limit (about 1 MB/s
throughout). Again no mismatch without a write error in the same pass.
The model's command log (`qemu-hubs-retry.err`) shows the cause. Each of
the five complete write passes covers every sector of the file except a few
sectors at the end of the file. Run 3 buffered also leaves a 24-sector
(12 KiB) gap at sector 236111 in the middle of the file. The file starts at
sector 12431, so the gap is at file offset 114524160. That is the reported
offset 114294784 plus the first difference 229376, and the gap length equals
the 3072 differing dwords. The mismatching bytes are the 12 KiB the guest
never wrote: the differing range is the unwritten gap. The differing bytes
are neither zero nor the poison pattern and were not compared with an
earlier pass, so what they are (older data of that file, another block's
data) is not shown. This is the dropped write that the Disk Write Error
reports, not corruption of data that was written. The command log has no timestamps, so the passes were separated by
their read and write phases and the writes of the following 40000 commands
were counted too, because buffered writes finish late.

Runs without the problem: mdd1 and mdb3 (Bulk-Only forced, about 111k
Bulk-Only commands, no UAS command): six rows clean in both; the rig flagged
mdd1 run 1 buffered for two "New Hardware Found: USB Disk" balloons (about 600
s and 605 s), which are the plug dialog and benign. mdk1 (control, UAS):
clean.
mdd2 was meant as a second Bulk-Only run but its install boot hung at
shutdown, the registry value was lost and the run used UAS (237k UAS
commands, 0 Bulk-Only); its six rows were clean, so it counts as a UAS run
with the candidate drivers, not as a Bulk-Only reading.

## Verdict from the UASDIFF-capable runs

Windows ME, piece16 on the UAS own-IOS path, emulated StoreJet, three
buffered and three unbuffered passes per leg:

| Run | Route | Result |
|---|---|---|
| mdk2 | UAS, control build | run 3 buffered: write error, then one mismatch; the 12 KiB differing are the unwritten gap |
| mdc2 | UAS, cli build | runs 1 and 2 clean; run 3 cut by the host limit at about 1 MB/s; no mismatch, no write error |
| mdc1r | UAS, cli build | all six rows clean (about 1.5 MB/s), no write error |
| mdk1 | UAS, control build | all six rows clean |
| mdd1, mdb3 | Bulk-Only forced (no UAS command) | six rows clean in each; mdd1 run 1 buffered was flagged by the rig for two benign "New Hardware Found: USB Disk" balloons at about 600 s and 605 s |
| mdd2 | meant as Bulk-Only | not a reading: the registry value was lost with a hung install shutdown and the run used UAS; its six rows were clean |

No mismatch occurred without a Disk Write Error and an unwritten gap in the
same pass, so the symptom is the dropped write and not corruption of data
that was written. The issue stays open only as that dropped write, which the
fixgap commits address; it is not a separate silent-corruption defect.
Whether Bulk-Only avoids the dropped write is supported by two clean legs
(mdd1, mdb3) and not proven. A rig that forces a route through the registry
now treats a leg whose command counts contradict the route as an
infrastructure result.

## What is not known

- What the differing bytes of the mdk2 mismatch are: they are neither zero
  nor the poison pattern, and were not compared with an earlier pass.
- Whether the dropped write needs the UAS route: two Bulk-Only legs (mdd1,
  mdb3) were clean, which supports it but does not prove it.
- Whether it needs ME (Windows 98 SE shows none so far) or the small piece
  size (default-size ME runs are clean so far).
- The cause of the dropped write itself belongs to issue 0001 and the fixgap
  commits.

## Trap round 3 (REUSE check)

The question was whether a stale timeout notice (an AEP) for an IOP address that IOS has already reused acts on a newer,
live request and so drops its write. A diagnostic build logged every AEP with the verdict of the request it found (hit
or miss) and a REUSE line for any hit on a live request whose serial differed from the last answered one. Four ME
piece16 UAS legs on the diagnostic build (tpq5 to tpq8) saw 27, 249, 211 and 45 AEPs; every one was a miss, no hit, no
REUSE line, no rearm and no completion of a live request. In tpq6 and tpq7 (877 663 to 946 047 UAS commands each, no Bulk-Only
command) the leg still showed Disk Write Error screens and read-back verify failures in the second buffered run, so the
dropped write occurred with zero AEP hits. Reuse of an IOP address by a stale AEP is therefore not the mechanism of the
dropped write, and the guard branch is not written.

What the log does show: each IOP that completed with unit status 1e had been outstanding for 21 to 41 s (tpq6:
30.4 s and 26.8 s; tpq7: 41.5 s, 38.7 s and 33.2 s; tpq3 on the earlier diagnostic build: 21.6 to 27.2 s), and in tpq7 the guest's
debug stream shows a corrupted stretch just before one of them (the 38.7 s one). So the failing request is one that stalls for tens of
seconds and then fails with an error status, not one that is answered by a wrong AEP. Why the request stalls is not known;
the lost-IOP and timeout work (issue 0001, fixgap) is where it belongs.

Other results of the same batch, none a REUSE hit: tpq4, tpq5 and tpq8 ended in a guest freeze (helper stream silent about
75 s, no ring-0 spin, V86 code running at 0000:0008 or similar low addresses), the same wild-execution family as the faults
of issue 0001; tpq1 was an infrastructure result (install boot stopped by the host with registry writes pending, arm not
Bulk-Only, so the registry values are unverified); tpq2, tpq3, tpq6 and tpq7 ran to the host limit with the helper still active.
The diagnostic runs that carry the REUSE line are tpq5 to tpq8; tpq1 to tpq4 used the earlier build and
cannot show a REUSE hit.

Evidence: the run folders uasbsod-tpq1 to uasbsod-tpq8 (sj-load-me) in the lane's scratch.

## Likely cause of the 21 to 41 s stalls, and the fixgap runs so far

Reading of the trap round 3 logs, inferred and not proven: the failing IOPs were delayed in the IOS caller before they
were published to the ingress FIFO, so their first-send budget was spent before the driver saw them. In tpq7 the trap
serial of IOP 528947 was taken at 3380.6 s and the IOP registered about 5700 IOPs later; it completed with status 1e at an
age of 33.2 s. The same split shows for tpq7 IOP 495575 and tpq6 IOP 464876; for the other six stalls the cause is an
inference from the age alone. The diagnostic build of those runs (wt/uasme-trap) lacks the fixgap commits, which take the
deadline at publication (record 0089 section 8). The command log of the emulated StoreJet shows tags 01 to 1f cycling
without a break and no overlap, and the xHCI98 stream ring and doorbell path matches ours, so no emulator, status-pipe or
xHCI defect is indicated. Not shown: that every ME write error on the release branch has this cause.

Two legs on a fixgap build (tpr1, tpr2; ME, 1 310 153 and 1 310 182 UAS commands, 0 Bulk-Only) had all twelve UASLOAD
rows pass with 0 errors and 0 verify failures at 1.4 to 2.3 MB/s and no Disk Write Error screen. Only tpr1 counts as a
piece16 reading: tpr2 is supporting only, because the rig marked it INFRA (the host stopped the install boot with
RdcUsbUasMaxPieceKB=16 pending, so the registry value is unverified). tpr1 was marked FAIL by the rig only for three
"New Hardware Found" balloons outside a run at about 630 s (benign, as in mdd1). The command sizes in the QEMU log (mostly
4096 bytes) are the same as in tpq7 and do not by themselves show the piece cap.

Two clean legs do not show that the error is gone. Of the 5 tpq legs that reached run 2 (tpq1, tpq2, tpq3, tpq6, tpq7), 4
failed there: tpq3, tpq6 and tpq7 with a Disk Write Error and verify failures (a dropped write), and tpq1 with a different
failure (every unbuffered write failed with Windows error 30 from the first operation of runs 1 and 2, 424 errors each; not a
write dropped after a stall and not analysed here; the rig had also marked tpq1 infrastructure, registry values unverified).
The tpq1 to tpq4 legs ran package 49c4b0e8 and tpq5 to tpq8 package 7f2fa485, both built from wt/uasme-trap, which does not
contain the fixgap commits (checked by git ancestry). Counting only the dropped writes, they occurred in 3 of the 8 tpq legs, so a
rate of about one leg in three; two clean legs would occur by chance in about four cases in ten at that rate. These builds also carry no
IOP trace, so the status 1e check is by UASLOAD result and screens only. A 34.4 s operation (tpr2) and an 18.8 s one
(tpr1) did occur on the fixgap build and completed without an error; what the publication-time deadline did in those is not
shown. Long stalls are therefore not shown to be gone, only the failed write was absent in these two legs. A further set of
runs on a fixgap build that carries the IOP trace follows.

Real drive (rd6, rd7: StoreJet 174C:5106, Bulk-Only forced, release package): the UASLOAD runs pass in both modes (rd6
400 MB: 0.91 and 1.40 MB/s write; rd7 200 MB: 1.01 and 1.35 MB/s write; errors 0, verify 0). Both then reached the rig's
step-8 limit (1800 s) in the 3 MB post-load copy and compare after "COPYTO F" was logged; the guest heartbeat continued.
The prepared drive does carry FROMSTK.BIN (2 097 152 bytes, contiguous), but with different content from the rig's file, so
the compare could not have meant anything; why the step stalled instead of reporting a difference is not yet isolated (the
release package writes no driver trace). The real-drive reading is the UASLOAD pass only until the follow-up run.

## Fixgap build with the IOP trace (tpt1 to tpt6), and the real drive again

Six ME piece16 legs on a diagnostic build of the fixgap head (branch wt/uasme-trace2 of the function-drivers repository: fixgap
plus a per-request trace on the debug port: entry, publication and its delay, answer, expiry, and a line for any request
outstanding over 10 s; package 4f07c4bd, against 0cb43bec of the two untraced legs tpr1 and tpr2). The driver's own log line
shows RdcUsbUasMaxPieceKB 16 set in five of them (tpt1, tpt3, tpt4, tpt5, tpt6); in tpt2 the registry import ran but nothing
was read back (it ended before the load).

- Rows that ran to the end of a run (UASLOAD buffered or unbuffered pass): tpr1 6, tpr2 6, tpt4 6, tpt1 2, tpt6 2, tpt5 1,
  tpt3 0, tpt2 0. In those rows there was no Disk Write Error, no VERIFY failure and no dropped write; that is all the sample
  shows, and only tpr1, tpr2 and tpt4 finished run 2.
- In tpt1, tpt3, tpt4, tpt5 and tpt6 no request expired or was slow (no "slow" and no "expire" line). The longest answer after
  publication was 360 ms (tpt4); the delay between a request's entry and its publication reached 16.4 s in tpt4 and 8.8 s in
  tpt1, and those requests completed normally, which is what the publication-time deadline is for (record 0089 section 8):
  long caller delays still occur on the fixgap head and in these legs did not cost a write. One early request (request 8, serial
  8) completed with unit status 16 in every leg that has the log (logged as st=16 in tpt6); it comes before the load and was not
  characterised further.
- The rig failed step 8 of tpt4 for two "New Hardware Found" balloons outside a run (benign), and tpt4 did not power off
  (the guest stayed at VMM addresses C00138C1 and C0013973, the shutdown family of issue 0074 in the Windows repository). tpr1
  was failed by the rig for the same kind of balloons.
- The other legs did not finish: tpt1 and tpt3 froze at VMM addresses (ring-0 spin, see issue 0074, the mid-load section, in
  the Windows repository); tpt5 froze with the helper silent, the rig judging "no sustained ring-0 spin", its samples
  alternating among VMM addresses and one low one; tpt6 froze with the processor at a low address (CS 0, EIP 0, like tpq5 and
  tpq8); tpt2 hung in the root-hub New Hardware install before the load (issue 0081 in the Windows repository). None of these
  showed an outstanding request in the trace.
- The trace writes a lot to the debug port: 21.7 to 134.9 MB per leg in the five legs that reached it, of which the TRAP3 lines
  are 4.4 to 27 MB. Each byte of that is a VM exit, so the trace may itself cause the freezes (the two untraced legs tpr1 and
  tpr2 finished; the freezing legs are all traced). That is not settled; control legs on an untraced build and without the
  load follow.

Real drive, third reading (rd8, StoreJet 174C:5106, Bulk-Only forced, 200 MB): the drive's FROMSTK.BIN had been rewritten to match
the rig's file in an earlier step, and the run found it already equal. Both UASLOAD modes pass (errors 0, verify 0) and the
post-load copy and compare passes (the helper's COPYOK line gives 31 s). The rig marked step 8 FAIL for one "New Hardware
Found: USB Mass Storage Device" balloon outside a run (benign). The earlier stalls of rd6 and rd7 in that step are
consistent with the mismatched FROMSTK.BIN: the DOS `fc /b` that compared it would write one line per differing byte; that is
inferred and the output was not captured. The rig now writes the file to the drive before the run, reports a missing file at
once and bounds the compare to 300 s.

## Two items left open above: tpq1's error 30 and request 8's status 16

A read-only reading of the logs by the lane (checked against the cited log lines), not a guest reading.

tpq1 (unbuffered writes failing with Windows error 30): the failing requests were rejected inside the driver before any
command was sent. For each first 1 MiB unbuffered write the debug log shows zero captured scatter entries for the request,
then the scatter planner refusing entry 0 and IOS receiving status 14 (media error); the emulated drive's command log
has no write in those first-megabyte block ranges, so the drive returned no status or sense and there was no unit
attention, media change or write protect to explain it. The buffered passes of the same runs had no errors. The cause is in
the diagnostic build of that leg (the older trap2 build, wt/uasme-trap): its snapshot of the request's logical scatter list
was bounded by the physical-list count, and a zero count made the snapshot empty. That leg also ran the default 64 KiB size
(the piece16 registry value was left pending by the stopped install boot), a configuration in which the other legs passed.
The shipped planner reads the logical list directly, so this is a defect of the diagnostic build and not of the 0.1.3.0 driver;
why IOS handed over a zero physical count only on the failing requests is not shown. tpq1 therefore says nothing about the
dropped write, and its 424 errors are not counted as one.

Request 8 (serial 8, "IOP status 16" before the load in every traced leg): status 16 is IOR status IORS_INVALID_COMMAND, which the
driver's disk dispatch returns for an IOS request function it does not support, before any command is sent (the trace shows it
answered at age 0 ms between successful requests, and the drive's command log has no matching command). So it is the expected
answer to an unsupported request, not a drive CHECK CONDITION and not a load error. Which function IOS sent is not decided:
the trace does not log the request function; the next trace build should.
