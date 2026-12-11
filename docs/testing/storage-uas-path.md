# The storage driver's UAS path, on the build host

What was run for design record 0057 (task 5.7): the UAS engine as the x86 storage driver's third transport, with the existing I/O Supervisor and NT upper sides. The build-host readings below use no guest, emulator or device; the guest readings are recorded separately below. These are the recorded runs of the working sources, including record 0057, section 10's power failure paths and transport identity corrections.

## The runs

Every script below exited 0. The host suites build against their fake kernel, hosts and engine entries; these readings do not establish operation on Windows 95 or Windows NT 3.1 to 4.0.

| Run | Result |
|---|---|
| `scripts/test-msfe.ps1`, MSVC 6.0 C, `/O2`, C++, Open Watcom 2 and WDK 7.1 amd64 | `rdcumsft` 68 checks, 0 failures on each leg |
| the same script's front end suite (`scripts/test-mswd.ps1`), MSVC 6.0 C and `/O2`, Open Watcom 2 | `rdcumswt` 3954 checks, 0 failures on each leg |
| the same, WDK 7.1 amd64, without the x86 UAS path | `rdcumswt` 1248 checks, 0 failures |
| its altered copies | 91 of 91 of the front end, 7 of 7 of `rdcumsiv.c`, 5 of 5 of `rdcumsio.c`, and 30 of 30 of the SRB part tested by `rdcumsft` caught |
| `scripts/test-msnt.ps1`, MSVC 6.0 C and `/O2`, Open Watcom 2 | `rdcumsnt` 2954 checks, 0 failures on each leg; 63 of 63 altered copies caught |
| `scripts/test-msxp.ps1`, MSVC 6.0 and Open Watcom 2 | `rdcumsxt` 113 checks, `rdcuasmt` 93, `rdcumsin` 11 with the storage image's names and 11 with the UAS image's names; 0 failures on each leg; 45 of 45 altered copies caught, 0 timed out |
| `scripts/build-msfe.ps1`, x86 | `rdcumsc.sys` built with `RDCUMS_WD_UAS`, and `rdcumsio.pdr` built; all 51 imports within `rdcumsc.imports`, both Windows 98 lists and `winwdm-surface.exports` |
| the same, WDK 7.1 amd64 | `rdcumsc.sys` built without `RDCUMS_WD_UAS`; imports within its amd64 list |

In all, 241 of 241 altered copies were caught: 133 through `test-msfe.ps1`, 63 through `test-msnt.ps1` and 45 through `test-msxp.ps1`. The final front end run includes the corrected, unique status-switch fragment for the allocation-failure altered copy; its earlier ambiguous fragment was not counted as a caught copy.

The x86 import comparison includes the existing `ZwWaitForSingleObject` allowance used by `build-msfe.ps1`; no import list changed. The NT host allow list passed too.

| Image | Bytes | SHA-256 |
|---|---|---|
| x86 `rdcumsc.sys` | 133536 | `49d465c0e9592d4536ea276c93b21e3aea3c642b4b06a65a9f6145a4de206fdc` |
| x86 `rdcumsio.pdr` | 6503 | `3657f894ad85fcef1b8499d6bf7b09ce5fac0d72a20ad3b2f4fff3f4a8d2a19c` |
| amd64 `rdcumsc.sys` | 74240 | `73efc8067c2dd61411dc5020b69faedc02812dc78677329562578867d1f1f8ac` |

## What the suites read

`tests/host/rdcumswt.c`, `TestUas`, reads the binding and the lifetime of the front end's UAS path:

- Compatible ids with `Prot_62` select the engine first, including a later mixed-case id in a long multi-string read again into a larger buffer. Ids without it, unreadable or malformed ids, an id with extra suffix text, and failure to allocate the compatible-id buffer try only the existing tables.
- The engine's `RDCUCL_E_PARAM` and `RDCUCL_E_NOT_SUPPLIED` refusals delete its host before binding Bulk-Only. Other engine failures end the bind without fallback.
- The engine host matches the lower device; the unit host has no lower device. The engine starts first, then the power worker, then the unit host. Failure to start the worker releases only the engine; failures to create or start the unit host end the worker and unwind the hosts. The transport's descriptor identity reaches Attach.
- Engine settings come from the driver key, with the other setting defaulted. The UAS choice is logged and unit notices reach the chosen upper side with the front end device. The NT side wraps the UAS unit table, never the engine table.
- Stop, surprise removal and removal close admission and drain the call in flight, stop the engine before the units, then delete the unit host before the engine host, each once. Removal also releases the device.
- Suspend runs on the passive worker before sleep passes below, once per sleep. Resume follows a successful wake completion below; the initial working request does not Resume. Shutdown suspends and is not followed by Resume. Bulk-Only power remains unchanged.
- A failed Suspend still passes sleep below and requires no Resume. Sleep-job allocation failure passes below with incoming status unchanged and without Suspend. A failed lower wake skips Resume, and a later successful wake still resumes.
- Stop drains a queued sleep before engine deletion. A wake still below does not hold up stop; its completion after a restart cannot resume the new engine. The worker's handle and WDM 1.0 lifetime routes drain and end it.

`tests/host/rdcumsnt.c`, `TestUasClass`, reads `NtClassOf`'s wrapping: distinct storage and UAS wrappers; metadata, match rows, settings, deferred, reset and power entries preserved; Attach, Detach and Work wrapped; unknown tables returned unchanged. Only the UAS entries run, notices stay under the instance hold, and the carried executor runs under the slot-layer hold.

Its interleaved command holds the NT side's gate while a flush goes through `rdcuasmu.c` into the fake engine. Recovery and engine stop finish the last completion before unit detach and host deletion; the leaving notice follows that completion, with no request or allocation left behind. This reads the ordering under the NT gate, not a guest's scheduling.

`test-msxp.ps1` holds the existing unit-over-transport and UAS transport cases and both builds of the I/O Supervisor side's names. `rdcumsft` holds the shared SRB part's cases. Their counts above are regression readings alongside the new front end and NT-side cases.

## Guest readings (task 5.7-R)

These are emulator readings with one disk on rdc-models2's StoreJet UAS
QEMU model, `usb-uas-storejet`: Bulk-Only at alternate 0, UAS at alternate 1.
They establish operation against that model, not a physical StoreJet drive.

### Windows NT

Three emulator readings, each single, passed: Windows NT 3.51 and NT 4.0 on
QEMU's xHCI at SuperSpeed with streams, and NT 4.0 on QEMU's EHCI at High
Speed without streams. Each ran under `WDMHOST.SYS` with the boot provider,
so the storage port was available before the disk class driver started.
The queue logs are identified by their suffixes `nt351-xhci-rq2`,
`nt40-xhci-rq2` and `nt40-ehci-rq2` under the common prefix
`mscuas-r1.mscuas.mscuas-`, with `.log` appended.

Every check of `stochecks`' `sj_checks` is recorded here. A dash means that
check does not apply to that speed, rather than a pass.

| Check | NT 3.51 xHCI | NT 4.0 xHCI | NT 4.0 EHCI |
|---|---|---|---|
| `uas-bound`: UAS path bound | PASS | PASS | PASS |
| `no-bulk-only`: no Bulk-Only attach or CBW after the guest storage boundary | PASS | PASS | PASS |
| `alternate-1`: SET_INTERFACE 1 succeeded | PASS | PASS | PASS |
| `command-iu`: UAS command IU for LUN 0 | PASS | PASS | PASS |
| `sense-iu`: successful UAS sense IU | PASS | PASS | PASS |
| `streams`: nonzero stream on a status or data endpoint | PASS | PASS | - |
| `streamless`: no nonzero streams at High Speed | - | - | PASS |
| `read-ready-iu`: High Speed read ready IU | - | - | PASS |
| `write-ready-iu`: High Speed write ready IU | - | - | PASS |
| `upper-side`: storage upper side `nt` | PASS | PASS | PASS |
| `imports`: no import failure | PASS | PASS | PASS |
| `started`: storage device started | PASS | PASS | PASS |
| `slot`: LUN 0 is an NT disk slot | PASS | PASS | PASS |
| `drive`: disk drive letter reached | PASS | PASS | PASS |
| `read-compare`: `ST READ ok`, byte compare | PASS | PASS | PASS |
| `write-compare`: `ST WRITE ok`, byte compare | PASS | PASS | PASS |
| `ended`: `ST END` reached | PASS | PASS | PASS |
| `no-fault`: run's own exit 0 | PASS | PASS | PASS |

Each queue job exited 0. The Bulk-Only check covers QEMU trace traffic from
the first alternate-1 SET_INTERFACE request and driver log traffic from the
first storage-driver line. It does not claim that no Bulk-Only traffic
occurred before the guest's switch: the power-on trace includes Bulk-Only
commands before that boundary. The earlier whole-trace check counted those
commands and failed; that is not evidence of a guest UAS fallback.

### Windows 95 OSR2

Two `mscuas-r1` emulator readings on QEMU's xHCI at SuperSpeed under
`WINWDM.386`, each single, did not pass. Their queue log suffixes are
`95osr2-xhci` and `95osr2-xhci-rq`, with the same prefix and extension as
above. The second followed the rig's child binding and probe fix: the
disk child's binding was pre-seeded and a yielding guest probe suppressed
critical-error dialogs.

The UAS path bound, alternate 1 was selected, and 31 streams were granted
on each of the three stream pipes (endpoints 0x83, 0x81 and 0x02). UAS
commands were answered with successful sense IUs, the storage upper side
was `ios`, the device started and the disk child was made. These observations
do not establish a drive letter or filesystem I/O.

The second run's checks passed `uas-bound`, `no-bulk-only` (with the guest
boundary described above), `alternate-1`, `command-iu`, `sense-iu`, `streams`,
`upper-side`, `imports` and `started`. They failed `host-compare`, `drive`,
`read-compare`, `write-compare`, `ended` and `no-fault`; the run reached its
time limit and exited 2. The first run also failed those completion checks,
and its earlier whole-trace `no-bulk-only` check failed. Neither run reported
a drive letter, so neither establishes a write/read compare. The failed
host comparison is not evidence of a byte mismatch in a completed transfer.

The later `devfix-uas95-probe` run showed IOS mounting D: and servicing
reads, with no helper output after the launch marker. The `w95fix-b1-uas95`
run recorded helper entry and `com1-open-failed`. The earlier Windows 95
completion failures were in the rig's helper output path.

The single passing emulator reading used Windows 95 OSR2 under
`WINWDM.386` on `qemu-xhci` at SuperSpeed with the StoreJet UAS model.
Guestq job `w95fix.w95fix.w95fix-b2-uas95` ran for 156 s and
exited 0. The rig was at `f3996948`, staged in `out/task-b/uas95leg`,
with these SHA-256 values for the relevant files from package `r1`.

| File | SHA-256 |
|---|---|
| `RDCUMSC.SYS` | `d103e6dfabd5096363337e9e4c5c0f7ea90e527ab55833295da8f78973c722e6` |
| `RDCUMSCW.INF` | `e8e591b35080a91a47b13e4301e9799702c9ec7e3ee166fcc26490b6824a6aae` |
| `RST95.EXE` | `b6b0e1560b868a6e5bc6097d9c45296176652fe2813f04e6aee69a8812130df5` |

All 16 checks passed. The UAS path bound with no Bulk-Only attach or CBW
after the guest storage boundary. QEMU recorded a successful selection
of alternate 1, a command IU for LUN 0, a successful sense IU and a
nonzero stream. The storage driver used the IOS upper side, resolved
its imports and started the StoreJet under `WINWDM.386`. The disk was
assigned D:, both guest byte comparisons passed, and the host read back
65,536 equal bytes. The guest reached `ST END`, the no-fault check passed
and the probe outcome was `ok`.

The helper recorded `com1-open-error=2` and `com1-open-last-error=2`,
consistent with the base having no Windows COM1 port. `com1-dos-relay`
records that the probe used its log for DOS to relay the lines to COM1
after the helper returned (record 0064).

The evidence is in `host.log`, `result.json`, `run-serial.log`,
`st95-status.json`, `qtrace.log`, `run-debugcon.log` and `readback.json`
in the `w95fix.w95fix.w95fix-b2-uas95` result folder under `resB2`, with
`w95fix.w95fix.w95fix-b2-uas95-wrapper.log` beside it.

The Windows 95 pass covers one system, one emulated controller and one
modelled disk. Other Windows 95 configurations and physical hardware
were outside this reading.

Windows NT 3.1 was not read: no FAT16 base was available.

## Readings through Setup (rdc-usb-windows task 18.7)

rdc-usb-windows task 18.7 places this storage set, which is the UAS
driver of Windows 95 and NT 3.1 to 4.0, in its package's `95\` and
`nt3-4\` folders beside the controller drivers (that repository's design
record 0072, section 2.5), and reads it installed by its Setup. These are
emulator readings, each single, with the same StoreJet UAS model on
`qemu-xhci` (SuperSpeed, streams) and one disk, through guestq on the
second remote machine (NT) or there and on this repository's build host
(Windows 95, as its table says).

- **Package.** An unsigned test kit: the 0.1.5.0 download with the storage
  set moved into `95\` and `nt3-4\` and its Setup programs built from
  rdc-usb-windows `b7673b506`. Installed `rdcumsc.sys`
  `23e6b3abd65eeb1c1ba2bccd537a9869e80eb9e050e635f9a2d2a9ce56f15be7` (the
  same file in both folders), `rdcumscw.inf`
  `3a2ec664a991a5e1cd3d5bdaf32b356e3c9e9de36b3e833f726511912fe39b10`,
  `RDCUINST.EXE`
  `4f9e4d20e70004ec1dbb2e1ae9fc66dfa8080ea8e26729a10f668cc9b761c8f9`.
- **rdc-winwdm.** The 1.2 release, as its `releases/rdc-winwdm-1.2` holds
  it: `NT3/SETUP.EXE`
  `fa569a72beac366d2716a9c981a2364b6a1155facb2f4880f566b3ce3c3c274d`
  (NT 3.x), `DESKTOP/SETUP.EXE`
  `1e85cd4434afb39e4bbc515ab0a3bacdd86b4d31434c2876a6866c8b65d1c324`
  (NT 4.0), `HOST/WDMHOST.SYS`
  `55ca18499321907bf51863b0672d8d565a23fbdc570dc4b67493493ac958e085`,
  `HOST/HOSTCTL.EXE`
  `1b2096e24948a6e85a32949065b4014095dd7cfa2a94d5551ad09c72b3ab3ba3`.
- **Rig.** `tests/guests/winwdm/uassetup.py`, at `ed153854` for NT and at
  the commit each row of the Windows 95 table names: rdc-winwdm's
  setup, then the package's `tools\rdcuinst\RDCUINST.EXE /yes`, then the
  host start, the guest's write and read with byte compare, a host
  readback of the written file, the drive unplugged by QMP `device_del`,
  and a shutdown. Its checks are `stochecks.py`'s `sj_checks` and its own
  install (a) and unplug (d) lines.

### Windows NT 3.1, 3.5, 3.51 and 4.0

| Job | System | Exit | Seconds | Checks |
|---|---|---|---|---|
| `fd160-uas-nt31-r5` | NT 3.1 | 0 | 328 | 25 of 25 passed |
| `fd160-uas-nt35-r5` | NT 3.5 | 0 | 281 | 25 of 25 passed |
| `fd160-uas-nt351-r5` | NT 3.51 | 0 | 768 | 25 of 25 passed |
| `fd160-uas-nt40-r5` | NT 4.0 | 0 | 271 | 25 of 25 passed |
| `fd160-bulk-nt40-r5` | NT 4.0, Bulk-Only | 0 | 274 | 20 of 20 passed |

Each UAS leg read: rdc-winwdm installed and its host service registered;
Setup's run exited 0 and named `rdcumsc.sys` hosted by rdc-winwdm; the
installed `rdcumsc.sys`, `rdcuxhci.sys` and `usbd.sys` equal to the
package's bytes; the UAS path bound, `SET_INTERFACE` 1, a command IU and a
successful sense IU for LUN 0 and a nonzero stream in QEMU's trace, with no
Bulk-Only attach or CBW after the guest storage boundary; the NT upper
side, its imports, the started device, LUN 0 a disk slot and a drive
letter; the guest's read and write compares and the host readback of
65,536 equal bytes; after `device_del`, the driver's `slot 0: device
removed`, the guest's `ST UNPLUGGED` and `ST END`, HOSTCTL's tree answering
and no stop screen within 240 s of the shutdown keys (the shutdown's last
screen was not judged).

The Bulk-Only leg sets `RdcUsbForceBulkOnly` to 1 in the medium's copy of
`rdcuxhcw.inf` (a test copy, SHA-256 beginning `66bc4201`), so the bus
presents the StoreJet's alternate 0 and the UAS engine is not tried: no
`UAS path bound`, a Bulk-Only attach at protocol 50 and CBW traffic, no UAS
command IU and no stream, then the same compare, readback and unplug
checks, all passing.

### Windows 95

Windows 95 runs rdc-winwdm 1.2's `WINWDM.386`
(`6fab3ddf82a68b520bd73a1de91d02ba9d19fb51a581c3eddcf5b68bc39d0044`, the
file its `DESKTOP/SETUP.EXE` installs). The guest's helper `RST95.EXE`
(`b6b0e1560b868a6e5bc6097d9c45296176652fe2813f04e6aee69a8812130df5`)
finds the drive and writes, reads and compares a file. Every job below
exited nonzero or was stopped; none passes as a whole. The paragraphs
after the table say what each one read.

| Job | System, leg | Where | Rig | Exit | Seconds |
|---|---|---|---|---|---|
| `fd160-uas-95osr2-l12` | OSR2, unplug | build host | `785012aa` | 1 | 1688 |
| `fd160-uas-95osr2-ctl3` | OSR2, no unplug (control) | build host | `785012aa` | 1 | 2219 |
| `fd160-uas-95osr2-s3r` | OSR2, unplug, 600 s shutdown wait | remote | `9b53f98e` | 1 | 2160 |
| `fd160-uas-95osr2-s4r` | OSR2, no unplug, 600 s shutdown wait | remote | `9b53f98e` | 1 | 2144 |
| `fd160-bulk-95osr2-b1r` | OSR2, Bulk-Only, no unplug | remote | `04c973a6` | 1 | 2117 |
| `fd160-uas-95osr2-g1r` | OSR2, no unplug, processor samples | remote | `04c973a6` | 1 | 1999 |
| `fd160-uas-95rtm-r4` | first release | remote | `ed153854` | 2 | 3185 |
| `fd160-uas-95rtm-g1r` | first release, processor samples | remote | `04c973a6` | 2 | 3286 |
| `fd160-uas-95osr2-h1r`, `-h2r` | OSR2, drive plugged in at the step | remote | `12c7ba77` | 2 | 2830, 2836 |
| `fd160-uas-95osr2-nd4` | OSR2, no drive (control) | build host | `48ba1aca` | 2 | 1149 |
| `fd160-uas-95osr2-nm2` | OSR2, drive, `rdcumsc.sys` not loading (control) | build host | `3c2781fa` | stopped | - |

`-b1r` and `-rtm-r4` ran on the rig just before the commits `04c973a6` and
`ed153854` that their rows name; the changes of those commits do not touch
those legs.

**Windows 95 OSR2, through the data compares.** In each OSR2 leg with the
drive attached from the power-on and the kit's `rdcumsc.sys` (every OSR2
row but `-h1r`, `-h2r`, `-nd4` and `-nm2`): Setup's Windows 95 route ran (`RDCUINST /yes` done, the
controller installed); the installed `rdcumsc.sys`, `rdcuxhci.sys`,
`INF\OTHER\rdcumscw.inf` and `IOSUBSYS\rdcumsio.pdr` equal the package's
bytes from `95\`; `rdcumsc.sys` loaded with all 66 imports resolved; the
UAS path bound with the I/O Supervisor upper side, and QEMU's trace shows
alternate 1, command and sense IUs and nonzero streams with no Bulk-Only
traffic after the guest storage boundary; D: was given, the guest's read
and write compares passed and the host read back the written file equal.
The Bulk-Only leg sets `RdcUsbForceBulkOnly` to 1 as the NT leg does: a
Bulk-Only attach at protocol 50, CBW traffic, no UAS command IU or stream,
and the same compares and readback passing. Its two failed rows, named
`LUN 0 is an slot` and `storage device started`, look for lines only the
NT upper side writes and do not apply to Windows 95.

**The unplug.** In `-l12` and `-s3r`, after QMP `device_del`, WINWDM
logged the drive gone and the disk child's and the drive's
`REMOVE_DEVICE` and the surprise removal, each 0, and the system went on
answering: the guest's batch copied a file on C: and compared it equal,
`dir D:` returned, D: was gone, the batch reached `ST UNPLUGGED`, and the
screen changed on Ctrl+Esc and again on Esc 33 and 64 seconds after the
unplug.

The earlier legs, whose batch waited in timed `CHOICE` steps after the
unplug, stopped in the first one with Windows still running. A control
without the unplug (`fd160-uas-95osr2-ctl2`, lost when its session ended,
its screens and serial log kept) stopped in the same first `CHOICE` with
the drive still attached, so the unplug is not needed for that stop; it
is taken as the rig's timed wait, as
`winusb9x.py` notes for `CHOICE /T` with another VxD; the legs above wait
by directory scans instead.

**The shutdown: not reached, with or without the unplug.** No OSR2 leg
whose Windows start used the drive powered off or showed the "safe to
turn off" screen. In the legs whose debug output was kept (`-l12`, `-ctl3`, `-ctl-nopull`,
`-nd4`, `-nm2`), WINWDM's shutdown pass ended with every stack told and none
passed over (the debug output of the box legs `-s3r`, `-s4r`, `-b1r` and `-g1r` was
not kept). In every OSR2 leg the screen went black, and the guest stayed so
for the 600 s `-s3r` and `-s4r` wait (unplugged and not); the Bulk-Only
leg `-b1r` stopped the same way within the same 600 s. The processor samples of `-g1r` after the exit to MS-DOS
are all at `A000:AE4B` to `A000:AEB2` with interrupts off: a loop in the
display memory window, which suggests no program is loaded there. Each earlier start of the
same legs, with the controller's driver not yet started, powered off.

In these legs the drive is attached from the power-on, so the firmware
meets it first:
QEMU's trace opens with SeaBIOS's own Bulk-Only commands to it (tag
`0x3e7`) before Windows starts, so it is also the firmware's disk on the
controller `rdcuxhci.sys` later drives. Two further controls on the
build host separate the parts:

- `fd160-uas-95osr2-nd4` (rig `48ba1aca`, exit 2, 1149 s): no drive
  attached, the controller's driver and its root hub started, the same
  batch less the helper and the D: probes. Windows powered itself off at
  the end of both of its later starts, the ones in which the other legs
  have the drive.
- `fd160-uas-95osr2-nm2` (rig `3c2781fa`, stopped after its second start):
  the drive attached from the power-on, `rdcumsc.sys` replaced in the
  medium by a file that does not load (WINWDM: `function driver
  rdcumsc.sys could not load`), the batch less the helper. The shutdown
  stopped the same way, black, the samples again at `A000:AE4B` to
  `A000:AEB2`.

So the stop needs the drive attached from the power-on (which also makes it
the firmware's disk on the controller) and does not
need `rdcumsc.sys` loaded. `rdcumsio.pdr`, this repository's I/O
Supervisor port driver file, was still loaded in `-nm2` with no upper
side to serve, so it is not excluded by these legs; nothing in them
points at it. Whether the stop is rdc-usb-windows's
`rdcuxhci.sys` and its shutdown hand-back of the controller to the
firmware (that repository's
design record 0060, section 18; its reading on Windows 95 owed under its
task 18.6-R) or the firmware itself is rdc-usb-windows's question; a
drive that the firmware never met could not be read here, as the root
hub reported no device when the drive was plugged in at the step
(`-h1r`, `-h2r`) or 25 s after the power-on (`fd160-uas-95rtm-lp1`, a
first-release leg on the build host, stopped once that was seen).

**Windows 95, the first release.** `fd160-uas-95rtm-r4`: Setup's route ran
(the New Hardware box, then `RDCUINST` installing the controller and
restarting), the installed files equal the package's, `rdcumsc.sys` loaded
with its 66 imports and the UAS path bound with alternate 1, a command and
a sense IU and streams. No drive letter came: at each New Hardware Found
box of the start with the drive (the root hub, then the StoreJet), the
guest stopped answering for 15 to 25 minutes at a time, its clock
standing, and the run reached its limit. The processor samples of
`-g1r` in those stops are in SeaBIOS's code (`CS` 0008 at `F0BC4` and
`ECAC3`, and `F000` code in virtual 8086 mode), which fits the
firmware's disk on the controller as on OSR2; the cause is not
established. The first release's install, the
UAS binding and the stops are read; the data path and the unplug are not.

Earlier jobs of these legs (NT `-r1` to `-r4`; Windows 95 OSR2 `-r1`,
`-r4`, `-l1` to `-l11`, `-c1` to `-c4`, `-ctl-nopull`, `-ctl2`, `-s1r`,
`-s2r`, `-nd1r` to `-nd3r`, `-nd3`, `-nm2r`, `-nd4r`, `-lp1r` and `-lp2r`;
the first release's `-r1`, `-l1` to `-l7`, `-r6` to `-r8`, `-r7r`,
`-r8r`, `-g1`, `-h1`, `-h1r`, `-h2`, `-h2r`, `-lp1` and `-lp1r`) ran with
rdc-winwdm pieces that were not the 1.2 release's, with a rig fault
later corrected (a path typed into the wrong box, a 600 s set-up wait, a
control that waited for a drive it did not have, or one named a control
that did unplug), or were stopped or never ran; they are not used here,
except `-ctl2`'s screens and serial log and `-lp1`'s root hub line
above.

## Storage power-worker emulator reading (record 0102)

**PASS.** A single Windows 95 OSR2 QEMU xHCI emulator reading used the
StoreJet UAS model. The test-only storage driver completed its
power-worker exit-event join after QMP removal. See the
[storage power-worker record](join-platform.md#storage-power-worker-emulator-reading).
