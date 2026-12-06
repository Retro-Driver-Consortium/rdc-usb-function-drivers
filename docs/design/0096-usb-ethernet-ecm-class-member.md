# 0096 - The CDC-ECM Ethernet miniport becomes a class member

## Decision

(maintainers: "Add a USB-ethernet driver") Record 0039 kept network drivers
out of this repository (question 472: "Network drivers are not copied over as
there will be a universal network driver pack soon") and carried one CDC-ECM
miniport, `rdcutnet.sys`, as a test member that no release stages. This record
changes that for one driver: the maintainers want a USB Ethernet driver that
rdc-usb-windows can carry on Windows NT 3.1 to 4.0 under rdc-winwdm's NDIS
host. The existing CDC-ECM miniport is the one to carry, because it is the one
read on that stack (its readings on NT 3.1, 3.51 and 4.0 on QEMU's usb-net,
rdc-usb-windows `docs/testing`), it is NDIS 5.0 with the WDM lower edge, and it
imports only names rdc-winwdm's host answers (`scripts/imports/rdcutnet.imports`).

Decided under the maintainers' standing instruction (take the recommended
option, an independent review to check it), recorded as delegated and not as the
maintainers' pick:

- **Which driver.** (a) The existing `rdcutnet.sys`, moved from `src/test/net` to
  `src/class/net`, the INF and class ids written by rdc-usb-windows
  (`rdcutnew.inf`); (b) a new vendor-specific miniport for a real adapter
  (AX88179, RTL8157), a driver project of its own. Recommended and taken: (a).
  (b) stays open and is not started: those adapters are vendor-class and need a
  maker's protocol, and a real device reading waits on the maintainers' leave.
- **Name.** (a) `rdcutnet.sys` and the service `rdcutnet` kept, the shown names
  changed to CDC Ethernet in rdc-usb-windows's INF; (b) renamed `rdcuecm.sys`.
  Recommended and taken: (a), so that the readings already made name the
  file the package carries. A rename later is a change of one file name in the
  build, the INF and the installer's table, and the maintainers may ask for it.
- **Where it is built.** The release tree of this repository is not changed: the
  image is built from this commit's sources by rdc-usb-windows's
  `scripts/build-class.ps1` (family `net`), as the serial front end is for the
  older systems, and rdc-usb-windows's `src/wdm/class.commit` pins this commit.

## What changed here

- `src/test/net/rdcutnet` moved to `src/class/net/rdcutnet`; `scripts/build-tnet.ps1`
  (default `-Out out\class\net`), `scripts/test-tnet.ps1`, `scripts/release_version.py`
  and the host test's header name the new path.
- The miniport's vendor string (`OID_GEN_VENDOR_DESCRIPTION`) is "RDC USB CDC
  Ethernet (ECM) miniport" and its comments no longer say test member.
- `src/class/net/rdcutnet/rdcutnet.inf` is still the Windows 2000 control INF
  for QEMU's usb-net alone; no package carries it.

## What stays

- The 98 SE, Me, 2000 and later packages carry no USB network adapter driver of
  this repository: those systems have their own or the universal pack's.
- Windows 95: the miniport read on Windows 95 OSR2 (rdc-usb-windows
  `docs/testing/w95-osr2-hubs-and-network.md`), but its package INF for 95 is
  not made; no row is in rdc-usb-windows's table for it.
- rdcuehci.sys: the UHCI, OHCI and EHCI paths are not read with this driver
  (QEMU's usb-net needs a configuration other than the core's first;
  rdc-usb-windows question 1828); the driver is read on `rdcuxhci.sys` alone.

## Receive and notify recovery

- A failed receive or notify transfer goes through the per-pipe retry policy.
  A status that means the device is gone or the miniport's halt stops retries
  for that transfer. The delay doubles from 10 ms to a 1 s cap, with at most
  16 rounds and one count per round per pipe. A successful input clears its
  pipe's retry count and restores the full-reset budget. A transfer that
  exhausts its rounds can start a full reset without a host hang check.
  Failed sends can also start a full reset. The retry cycle backs off between
  input-driven attempts. The miniport stops requesting or starting resets
  after four attempts without a good input. An explicit host reset is still
  accepted.
- The retry round aborts each failed input pipe before resetting it, one step
  at a time through the shared control transfer. Failures flushed by the
  abort do not request another fix. Allocation failure spends no device
  retry round and starts no reset. An input or pipe fix retries allocation
  after 1 s or joins an already armed retry. A full reset retries the same
  step after 1 s, within the overall reset deadline.
- `TnReset` starts or joins the six-step abort/reset chain and returns
  `NDIS_STATUS_PENDING`. The main timer calls `NdisMResetComplete` once,
  after the chain and queued completions settle and the outstanding NDIS
  packet is returned. The Windows 2000 DDK macro uses the miniport block's
  completion handler and adds no import. WKNDIS supplies that handler.
  Sends during the reset return `NDIS_STATUS_RESET_IN_PROGRESS`. Failed
  steps fail the reset. A device-gone step ends it successfully and leaves
  inputs stopped. So does a reset whose six steps all failed with
  `USBD_STATUS_DEV_NOT_RESPONDING`, a rule of the miniport's own: the
  aborts are the host controller's own work, and `rdcuxhci.sys` answers so
  when the device's slot is gone or the controller is shut down (as at an
  unplug, where the reading showed `NT c0000001 USB c0000005` on every
  step); in either case the inputs have nothing to resume. Fewer such steps
  keep the failed attempt and the four-attempt bound.
- The watchdog tracks control and bulk-OUT submits by sequence, including
  the zero-length send stage. It cancels at 6 s and gives up at 12 s of
  accumulated watchdog time on the same submit. It runs in a timer of the
  miniport's own, ticking every 500 ms from a successful initialize until
  Halt, and not in `CheckForHang`: WKNDIS stops the hang check outside the
  ready state and during a reset, and at withdrawal it waits for the
  pending send before it calls Halt, but it keeps running the miniport's
  timers. So a send stuck when withdrawal starts is still cancelled and
  then completed as failed, and removal reaches Halt. `CheckForHang` only
  reads the state the watchdog and the retry rounds leave. The overall
  reset deadline is 30 s, counted by the same tick while a reset runs or is
  pending. A timed-out control step can be abandoned. Giving up a control
  step makes `CheckForHang` answer TRUE until four resets without a good
  input, so the host can still reset an adapter whose inputs the watchdog
  stopped. A stuck send is completed as failed and the send buffer remains
  reserved until its IRP comes back.
- Halt first closes submissions and timer arming, then retires the three
  timers (each cancelled and its function waited for), and only then
  cancels the transfers, so the watchdog never cancels or frees an IRP that
  Halt holds. The transfers get two 5 s waits. If transfers remain, Halt
  skips deselection, fails any remaining send and leaves the adapter to the
  last completion. Orphaned adapters and abandoned synchronous requests
  hold a count in `TnLate`. The unload hook waits for the count to clear and
  chains any existing unload handler.
- Timer storage outlives the adapter. WKNDIS's timer DPC reads the timer
  through its storage before it looks at the adapter, and its cancel
  answers TRUE once the firing is withdrawn even when the kernel DPC is
  still queued or running on another processor (rdc-winwdm 1.2,
  `src/ndis/wkndis.c`, `miniportTimerDpc` and `NdisCancelTimer`). The three
  timers are therefore one block apart from the adapter, kept on a list at
  Halt (and when initialize fails after the timers were set up) and freed by
  the unload hook, after the wrapper's unload, a second wait for `TnLate`
  and a 50 ms pause. The list grows by one small block per halted adapter
  and per failed initialize while the driver stays loaded.
- What stays: a completion routine counts itself out of `TnLate` as its
  last call, but the lock release and its return still run in this image
  after the count reaches zero. `IoSetCompletionRoutineEx`, which keeps a
  driver loaded through its completion routine, exists only from Windows
  XP, so on NT 3.1 to 4.0 the unload hook's 50 ms pause is what covers
  those few instructions, as it covers a timer DPC still queued at Halt.
  The pause is time given, not a proof that they have returned: a DPC or a
  completion held past it on another processor would still run in freed
  storage or an unloaded image. A completion that never comes keeps the
  unload waiting, because it still holds its count.
- Checked builds (`DBG`) and the reading image of `build-tnet.ps1 -Diag`
  (`TN_DIAG`; `DbgPrint` is the one import it adds, so it is never shipped)
  log full reset attempts, failed and gone steps, watchdog cancels and
  give-ups, reset completion and exhausted attempts. The shipped image logs
  nothing.
- The select-interface request is sized from the alternate's own endpoint
  count, the notification buffer from the interrupt endpoint's packet size
  (at least 16 bytes, at most 64), and the wait after a cancel in `TnSync`
  is bounded to a second 5 seconds. The late completion frees an abandoned
  request.
- Read in a guest (rdc-usb-windows `docs/testing/ntusbnet-readings.md`, the
  build of commit `09a63e22`): the miniport on NT 3.1, 3.51 and 4.0 against
  QEMU's `usb-net` (14, 17 and 21 checks of the NDIS host rig), and against
  a simulated CDC-ECM adapter (over usb-redir) in the hang and host-reset
  legs (all three systems; the shipped image passed both) and the one-stall
  leg (NT 4.0 only, on an earlier build, as said below). One bulk IN stall after 30 frames, and again after the
  replug: the retry round reset the pipe, the halt was cleared, every ping
  was answered (NT 4.0, on the earlier shipped build of `98d658ad`). One bulk
  OUT request never answered: the watchdog cancelled the send 6.8 to 7.5 s
  later and the miniport reset itself (the shipped image on NT 3.1, 3.51 and
  4.0; the steps read from the `-Diag` image of `98d658ad`, which logs them,
  on NT 4.0 and NT 3.1). Thirty bulk IN stalls in a row: the shipped image
  passed on NT 3.1, 3.51 and 4.0, and the `-Diag` image of `98d658ad` showed
  `CheckForHang` answering TRUE, the host calling `Reset`, the miniport
  answering pending and completing it with `NdisMResetComplete` (status 0)
  after its pipes were aborted and reset, several times in a run (NT 3.1,
  3.51 and 4.0). Not read
  in a guest: a real adapter; a host controller driver that refuses
  `RESET_PIPE` with transfers queued; a control step cancelled by
  `CheckForHang`; the retry rounds running out; the reset deadline; the
  give-up state; Halt's deadline and orphaning; the unload chain; notify
  recovery.
- xHCI98: its NetReset gates its own queue, uses no USB pipes and completes synchronously, so it has no counterpart for the asynchronous completion.

## Tested by

The host suite of `scripts/test-tnet.ps1` and the build with its import check,
unchanged in what they read; the guest readings are rdc-usb-windows's
(`docs/testing/ntusbnet-readings.md`).

xHCI98: its `src/net` is Thunderbolt networking (`src/net/ndis5`); it has no
CDC-ECM adapter driver of its own (a read of its tree, not a trace), and usb-wdm-free's
`cdcnet` (ECM, NCM, RNDIS), which the maintainers keep outside this repository
(question 472), is not touched by this record.
