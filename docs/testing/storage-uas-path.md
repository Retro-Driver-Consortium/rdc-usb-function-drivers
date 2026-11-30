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
