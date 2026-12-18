# 0104 - UAS: the idle watchdog timer, and the private and normal paths

**State.** Proposed. Roadmap task 5.9 (xHCI98's
speed). Section 2 corrects record 0089 section 18.6, which says one
command in flight costs one timer set and one cancel; the code sets the
timer twice and cancels it once (below). Companion record in rdc-usb-windows: its record 0268 (the
interface, the bus driver's side and the per-command profile with its
ranking).

## 1. Why

On one real laptop (Windows 98 SE, one SuperSpeed UAS drive, one command
in flight at 64,512 bytes, a single reading per build) release 0.1.8.0
gives about 147 MB/s and xHCI98 about 207 MB/s. The profile of
rdc-usb-windows record 0268, section 1.1, puts the largest host-side cost
this project controls in the watchdog timer's programming on the
per-command path: KeSetTimer about 50 us in the inline turn and 26 us in
the DPC turn on that machine, plus a cancel whose cost was not measured.
Those figures are from the 0.1.7.0 measurement build, before record 0089
section 18.6; the gain expected here for 0.1.8.0 (60 to 100 us per
command) is extrapolated from them and is to be read.

## 2. The idle watchdog timer

Record 0089 section 18.6 arms the one-shot watchdog only when none is
armed or the nearest deadline is earlier than the armed due time. With one
command in flight it still programs the timer three times per command:

1. The inline turn's preamble scan finds the completed piece's DONE action
   already due and asks for a 1 ms wake, earlier than the armed due time,
   so it re-arms (a cancel and a set inside KeSetTimer).
2. The same turn's final scan finds nothing outstanding and cancels.
3. The next request's DPC turn finds no timer armed and sets it.

Changes, in `src/basic/storage/rdcumsis.c` (`IsWatchScan` and its callers
in the calldown turn):

- **Due actions in a calldown turn's preamble ask for no wake.** The
  preamble scan of `RdcuMsIsDpc` (`RdcuMsIsTimedDpc`) runs right before the
  same turn's dispatch loop, which pops due asynchronous actions up to its
  batch of eight; a full batch makes the turn return "more", and the
  caller runs it again. So in that scan an action whose due time has
  passed contributes no delay. An action due later still does. The
  guarantee is the turn's final scan, which always runs when the timer is
  in use and keeps the 1 ms wake for any due action still queued (one
  queued after the dispatch loop's last look, or past a full batch). The
  watchdog's own scan and the unit removal scan keep the 1 ms wake too.
  The AEP timeout scan names one IOP and never looks at the asynchronous
  actions or programs the timer, as before.
- **Idle leaves the timer armed.** A scan that finds nothing outstanding
  no longer cancels the armed timer. The timer is one-shot; when it fires,
  its DPC clears the armed due time and rescans; with nothing outstanding
  it arms nothing. So an idle engine takes at most one wake after its last
  command, and while commands come and go the timer is set about once per
  timeout period instead of twice per command. A scan with nothing
  outstanding that finds the armed due time already passed clears it
  (without a cancel), so a lost expiry cannot leave a stale due time that,
  after a long idle, the wrapped comparison would read as still in the
  future.

Unchanged: the per-IOP deadlines, the answer limit of eight, the port
cutoff and fence, the stopped-ingress path, the rule that the timer starts
only after acceptance, the re-arm of a timer overdue by more than a second,
and the static DPC and timer of the held side image (a stale expiry only
rescans; the image is never unloaded, record 0089). The legacy route has no
timer and is unchanged. Both the private and the normal submission paths
(section 3) take this change. `rdcumsis.c` is also built into the
Bulk-Only storage driver, `rdcumsc.sys`, whose side turns the timer on
under NTKERN in the same way, so the change applies to it on Windows 98
and ME as well and is read there too (section 5).

IRQL and locks: `IsWatchScan` keeps its statement (DPC or IOS timeout
event, no lock held on entry, the side lock taken inside, the timer
programmed under it); the new argument that says "preamble of a calldown
turn" is a plain value.

## 3. The private path and the normal path

The UAS driver must work on any USB stack (maintainers: "This UAS driver
needs to work with both the private path and normal path on other USB
stack."). The "private path" is rdc-usb-windows record 0268's own-client
map pump: when this UAS driver runs on rdc-usb-windows's xHCI driver,
that bus driver recognises it by the streams and transfer policy requests
it already sends (`IOCTL_RDCU_STREAMS_EXT`, `IOCTL_RDCU_TRANSFER_POLICY`)
and, with its setting `RdcUsbXhciUasMapPump` on, maps its bulk transfers
without waiting for a map-done DPC. Nothing changes in this driver for it:
every URB is sent by `IoCallDriver` on every stack, and on any other stack,
or with the setting off (the default), the normal path is the one taken.
The normal path is the default and the fallback; nothing on it is slowed
or bypassed for the private one. The bus driver's start log line
(rdc-usb-windows record 0268) names whether the pump is on; this driver
logs, once per device at start, whether its transfer policy request was
answered (our bus driver) or refused (another stack), so a log shows which
path was possible.

## 4. Version skew

| UAS driver | Bus driver below | Path |
|---|---|---|
| this record | rdc-usb-windows xHCI with record 0268, setting on | own-client pump |
| this record | rdc-usb-windows xHCI with record 0268, setting off | normal |
| this record | rdc-usb-windows xHCI 0.1.8.0 or earlier, or any other stack | normal |
| 0.1.8.0 or earlier | rdc-usb-windows xHCI with record 0268, setting on | own-client pump, without the idle timer |

## 5. How it is tested

Host tests (`tests/run-host-tests.ps1` and the UAS and storage suites):

- Timer: one set across many single-in-flight commands, no cancel when
  idle, the due DONE action in the preamble asking no wake, a due action
  after the dispatch loop still woken by the final scan, a full batch
  returning "more", an earlier deadline, re-arm after expiry, a stale
  expiry with nothing outstanding, an overdue due time cleared when idle,
  a wrapped due time, the overdue re-arm, timeout, removal and stopped
  answers. Mutants: cancel when idle again, skip a due action in the final
  scan, drop the final scan, drop the "more" return, ignore an earlier
  deadline, keep an overdue due time when idle.
- Paths: the start log line for a transfer policy request answered and
  refused; no change to the send path (the adapter's existing tests).

Guest readings for section 2 (emulator; integrity, surprise removal,
sleep and resume): Windows 98 SE and ME, the UAS driver on
rdc-usb-windows's xHCI driver; Windows 98 SE, the UAS driver on another
bus driver (rdc-usb-windows's EHCI driver with a high-speed UAS device),
so the timer is read on a stack without any private path; Windows 98 SE
and ME, the Bulk-Only storage driver; and on Windows 98 SE one IOP that
really times out (a stalled device) with the timer left armed while idle
before it. Windows 2000 and XP do not run the IOS side and its timer; they
are read for the UAS driver's unchanged path (integrity) only.

The stalled-device reading (emulator, rdc-usb-windows's leg
`98se-uas-stall`): after 45 s idle the host limits the UAS disk's reads to
1500 bytes a second and a DOS box copies a 192 KiB file from it. The
driver answers the held read with IORS_TIME_OUT (status 1E) about 20 s
after it was issued, answers the requests behind it the same way, and
resets the device. DOS then asks "General failure reading drive F, Abort,
Retry, Fail?". Once the host has lifted the limit, one Retry finishes the
copy, and the disk is copied to and compared directly, with no replug or
restart. That was so in every run in which the Retry reached DOS: six
with the 0.1.9.0 drivers of this record, three with 0.1.8.0's, and two
with the Bulk-Only storage driver on the same SuperSpeed port as a
control. Earlier readings that reported a copy that never returned were
a rig fault: the DOS box had inherited a null input and a file as its
output from the rig's helper, so the question was never shown and no key
could answer it. In one of the six 0.1.9.0 runs, after the copy and its
direct write had finished, the next hidden DOS box the rig started did
not return; no disk request was outstanding and the driver had no
request in hand. It did not recur in the other runs or in three control
runs without the limit; its cause is not known. No real machine was
read.

Both paths (rdc-usb-windows record 0268 section 6): Windows 98 SE and ME,
2000 and XP with two processors, and XP x64, with the pump setting off
and on: integrity, surprise removal, sleep and resume; a foreign stack
(Windows 98 SE on rdc-usb-windows's EHCI driver with a high-speed UAS
device): the normal path. Real machine: the user test pack of
rdc-usb-windows record 0268 section 6.

## 6. For the maintainers

Nothing is asked here; the shipping choice for the pump is rdc-usb-windows
record 0268 section 8.
