# tests/guests/devleg

Readings of device cases that no other rig of this repository reads, each with none of rdc-usb-windows's drivers installed and the device on the controller the leg names: Windows' own RNDIS driver bound to QEMU's `usb-net` by `rdcurnds.inf`, and the test set's USB Audio 1.0 driver `rdcuuac1.sys` bound to QEMU's `usb-audio`. Every run is a reading on an emulator machine and is recorded as one (`AGENTS.md`, "How work is done"). Nothing of rdc-usb-windows is tracked here: the guest machinery is imported from a checkout of rdc-usb-windows, as the audio rig at `tests/guests/audio` does.

## Files

| File | What it does |
|---|---|
| `run_devleg.py` | One reading on one guest (`leg`), a finished reading's checks again (`check`), and the host-only self-test (`selftest`). It subclasses rdc-usb-windows's reading E0 (`tests/guests/run_e0.py`) for the boot, the screens, the poller and the overlay, and adds the controller, the device's plug, the guest's leg (made as text by this file) and the record's `case` and `controller` |
| `devnode.py` | The generic device argument validator and generated NT and 98 SE guest programs |
| `RDCUHDT.INF` | Test only, never staged: binds `rdcuhdu.sys` to QEMU's `0627:0001` devices on 98 SE, for `--hid-status`. Written new |
| `devcheck.py` | Every check, as pure functions over the guest's `E0 LOG` blocks (`tree`, `netq`, `ping`) and its `E0 EXIT` and `E0 CHECK` lines |

## The controller

`--controller uhci|ohci|ehci`, as the NT kind of `tests/guests/winwdm/run_clswdm.py` gives them (`NT_CTL`): PIIX3's UHCI, an OHCI, or ICH9's EHCI with its three UHCI companions, the device on bus `x1.0`. The machine has no xHCI, so no xHCI cell is read here (Windows XP to 7 have no xHCI driver of their own, and the package that supplies one is not installed by this rig). The guests use their own USB drivers; on 98 SE there is no EHCI driver of its own, so with `ehci` the EHCI function stays unbound (its wizard is answered by the host) and a full speed device is served by a companion UHCI.

## The cases

- `rndis`, `--system xp|xp64|vista|7`, `--pkg` a folder holding `rdcurnds.inf` (the INF with its `DriverVer` date filled in). One start: the INF staged (XP and XP x64: copied into `%SystemRoot%\INF`; Vista and 7: `pnputil -a`), `usb-net` plugged by the host on QEMU's user-mode network (`-netdev user`), the guest waiting up to 420 s for an address in 10.0.2.0/24, then a ping of the gateway 10.0.2.2, E0CM's device tree, WMI's adapters, `ipconfig /all`. The binding is by the id the INF names, as the earlier XP reading of `rdcurnds.inf` found it (`docs/testing/inf-packages.md`: Windows chose the INF for QEMU's `usb-net` by `USB\Class_02&SubClass_02&Prot_FF`); a device that stays unbound is a result of the leg, not a stop of the rig. Vista and 7 are the 32-bit systems: the 64-bit ones need a signed catalog, which this INF-only package has none of.
- `uac1`, `--system 98se`, `--pkg` a folder holding `rdcuuac1.inf` and `rdcuuac1.sys` (the test set's `test\98-me\uac1`). Phase 1 stages the INF where Windows looks (`E0UAC1.BAT stage`), phase 2 plugs `usb-audio`, whose wizard is answered by the host (`--cdrom` is 98 SE's disc), and reads the image in `SYSTEM32\DRIVERS` and the device tree. No sound is played.

## The checks

| Check | PASS when |
|---|---|
| `stage` | the staging exited 0 (and for `uac1` the guest's `audio-uac1-stage` said PASS) |
| `bound` | the device's node is named with `(RDC)` and its WMI driver record names the RDC provider and `rdcurnds.inf` or a published OEM INF (`rndis`); every audio function under the device is named with `(RDC)` (`uac1`) |
| `started` | the node has problem code 0 (every node under the audio device, for `uac1`) |
| `nic`, `connected` | WMI lists an adapter of `VID_0525&PID_A4A2` whose NetConnectionStatus is 2 |
| `dhcp` | an IP-enabled configuration holds an address of 10.0.2.0/24 |
| `ping` | `ping 10.0.2.2` exited 0 and printed a reply with `TTL=` |
| `file` | `rdcuuac1.sys` is in `SYSTEM32\DRIVERS` |
| `ended` | the guest said `E0 END` |

A check the guest did not answer is NOT READ, never PASS.

## Running it

```
python tests\guests\devleg\run_devleg.py selftest
python tests\guests\devleg\run_devleg.py leg --case rndis --system xp --controller uhci --base <disk> ^
    --pkg <folder> --e0cm <E0CM.EXE> --run <folder> --qemu <qemu-system-x86_64> --windows <rdc-usb-windows>
python tests\guests\devleg\run_devleg.py check <run folder>\xp
```

`--port` is QMP's port, VNC's the next one; without it the environment's `GUESTQ_PORTBASE`. A reading starts from a new `--run` folder. Exit codes: 0 every check passed and the guest ended; 1 a check failed; 2 the reading did not end or a check was not read; 4 a file missing or the run folder in use.

## Throwaway signing case

`--case sign --system 1064pc|8164|764|vista64|xp64` reads the signing policy
with no USB device plugged. The controller remains UHCI by default, or the
controller named by `--controller`; no xHCI is added. The two newer profiles
use qwerty, i440FX and 4096 MB; Vista and 7 use their matrix boot-menu handling.

`--pkg` is the flat signed output of [the signing helper](../signing/README.md):
`rigtest.cer`, one signed INF, CAT and SYS, and `unsigned` containing the
original unsigned INF and SYS under the same names, with no catalog. Populate
the control after signing, since the helper signs every SYS in its input.

Phase 0 is a start of its own: add the certificate to Root and TrustedPublisher,
request test signing, read the boot entry, and power off. Vista attempts its
load-options fallback only if requesting test signing failed. Phase 1 reads
the boot entry again, copies the package to disk, runs the unsigned control first (its staging and its service, since
Authenticode hashes ignore an embedded signature, so the catalog of the signed package, once staged, may also validate the
unsigned copy of the same image), then stages the signed INF with
`pnputil /add-driver` on 10 or `pnputil -a` on 8.1, Vista and 7. The guest
captures the package listing and compares the published OEM INFs against the
signed input. This also works when PnPUtil omits the OEM filename. The watcher
sends Escape to the unsigned prompt during the unsigned control.

Use `--sign-uas --controller ehci` with a signed `rdcuas` package. After
staging, the guest restarts with a UAS device and one disk present at boot.
The guest checks
that the device started with `rdcuas`, that the demand-start service is running,
and that the installed SYS matches the signed input. For a legacy kernel
service, the rig creates and starts a service for the copied SYS, captures the
result, then stops and deletes the service.

The pure checks require both successful certificate additions, `testsigning Yes` (or, on the Vista fallback, the load option
`DDISABLE_INTEGRITY_CHECKS`)
before and after the cold start, a successful package copy and signed staging,
and a published OEM INF for the staged input. The `kernel` check requires the
signed image to start. The `control-stage` check passes when the unsigned
staging is refused. The unsigned INF is the original input. It may have no
`CatalogFile` entry, or it may name the catalog that is absent from the control
folder. Record a successful staging exit as a failed control check, and keep
any unsigned-prompt interaction in the reading. The `control` check separately
requires successful service creation and an answered start that returns 577. Missing evidence is NOT READ. XP x64 is selectable, but lacks `bcdedit`
and `pnputil`, so these unavailable policy and staging checks remain NOT READ.

```
python tests\guests\devleg\run_devleg.py leg --case sign --system 764 --base <disk> ^
    --pkg <signed-folder> --e0cm <E0CM.EXE> --run <new-folder> --qemu <qemu-system-x86_64> ^
    --windows <rdc-usb-windows> --port <QMP-port>
```

## Generic device case

`--case devnode` reads a package's binding, start and removal with a named USB
device. Its profiles are `98se`, `me`, `2000`, `xp`, `xp64`, `vista`, `7`,
`vista64`, `764`, `8164` and `1064pc`, on any of the three controllers.

Required arguments are `--device-args`, one device model followed by comma
separated `key=value` scalar properties, `--hwid`, a hardware-id substring, and
`--service`, the expected driver service name. The host adds
`bus=x1.0,port=1,id=e0dev`; these properties and `driver` cannot be supplied or
repeated. Properties accept letters, digits, underscore, dot, colon, slash,
plus, at sign and minus. Whitespace, quotes, empty properties and extra command
options are rejected. The `usb-storage` model defaults to the rig's per-run
FAT test disk and accepts `removable=on` or `removable=off`. Supply a model that works with the rig's devices and backends.
`--expect-binding` is description text, default `(RDC)`, matched without case.

`--pkg` holds plainly named INFs at its root and their installation files. All
root INFs are staged. NT first copies the package to the system disk. Windows
2000 and XP add the copied package folder to the guest driver search path so
the INF stays beside its files. Vista through 8.1 use `pnputil -a`. 10 uses
`pnputil /add-driver`. On 98 SE and ME the first start copies the package and INFs,
then powers off; the next plugs the device. The wizard can obtain files from
the copied package. Supply `--cdrom` when the guest needs its installation disc.
On every x64 profile, including XP x64, the package is the signed output of
[the signing helper](../signing/README.md), with `rigtest.cer` at its root.
A separate first start runs its PHASE0; installation follows the cold start.
There is no phase 0 on 32-bit systems.

Use `--inbox` on 32-bit profiles to run the same plug, start and removal
checks without staging any INF. For the release 1 Bulk-Only storage case on
Windows 2000 and XP, pass `--service USBSTOR --expect-binding "USB Mass Storage Device"`.
Windows ME also uses its inbox storage driver. On Windows 98 SE without NUSB,
the release storage package supplies `rdcumsc`: `rdcumsc.inf` and `rdcumsc.sys`
with the port driver bridge `rdcumsio.inf` and `RDCUMSIO.PDR` for the unit's
child devnode, built by `scripts/build-msfe.ps1` (no `-LogE9`), with `--service rdcumsc
--expect-binding "USB mass storage (bulk-only) (RDC)"`. The rig refuses a 98 SE or ME
package holding `rdcumsc.sys` without the bridge.

The guest waits up to 420 seconds for the matching node to start with the
expected description (and service on NT), records its tree and query, asks the host to unplug, waits up to 120 seconds,
and records the tree again. NT reads service state with `sc query <service>`
or WMI and matches hardware and compatible IDs through WMI. 98 SE and ME match
their enumeration registry values against the tree. This allows
class-code matches as well as vendor/product matches. The instance ids found
before unplug identify the nodes checked after unplug. Expectations are saved
in `result.json` and reused by `check`.

| Check | PASS when |
|---|---|
| `stage` | package staging succeeded or the explicit inbox path was recorded |
| `bound` | the host confirms the plug, the inventory completes, and every matched instance appears in the tree with the expected description and, on NT, service |
| `started` | the initial tree covers every matched instance, each with problem code zero and `DN_STARTED` set |
| `service-running` | NT names the expected service on every matched instance and its service query gives state 4 RUNNING |
| `removed` | the initial snapshot identifies every matched instance, the host confirms unplug, and a successful post-unplug tree omits those instances or shows `DN_STARTED` cleared |
| `ended` | the guest said `E0 END` |

On x64 the certificate, test-signing and next-start boot-mode checks of `sign`
also apply. XP x64 lacks the boot-mode query, so those checks remain NOT READ.
`service-running` remains NOT READ on 98 SE and ME. Missing inventory, tree or
service fields keep the checks that depend on them at NOT READ. A completed
inventory with no match fails binding and start. The service may remain loaded
after unplug.

```
python tests\guests\devleg\run_devleg.py leg --case devnode --system xp --controller uhci --base <disk> ^
    --pkg <folder> --device-args "usb-kbd" --hwid "VID_0627&PID_0001" --service rdcuhdu ^
    --e0cm <E0CM.EXE> --run <new-folder> --qemu <qemu-system-x86_64> --windows <rdc-usb-windows> --port <QMP-port>
```

`--hid-status` (98 SE, with a package; roadmap task 6.6-R, design record 0023,
section 13) adds the reading that no HID class stand-in answers where Windows
has its own HID class. The package holds `RDCUHDT.INF` and no other INF, `rdcuhdu.sys`
and the class rig's reader `rdcuhcrd.exe`; one with `hidclass.sys` is refused. Once the
device (`usb-mouse`) has started under `rdcuhdu.sys` with a started `HID\` node
below it (asked every 30 s, 20 times), the guest asks for a second, QEMU's
`usb-wacom-tablet` on port 2, which Windows' own HID minidriver takes by its
class. It waits (every 30 s, 40 times) until both devices have started, each
device's key names its own minidriver (`NTMPDriver`: `rdcuhdu.sys`,
`hidusb.sys`) and each has a started `HID\` node below it. Only then does it run
the reader; the tree sent is the one of that moment. `--hwid` is
`USB\VID_0627&PID_0001`, with its bus, and `--service` is `rdcuhdu`. Four checks
more:

| Check | PASS when |
|---|---|
| `two-minidrivers` | each device started with problem code zero, its driver key naming its own minidriver |
| `registered` | each device has a started `HID\` node below it, which Windows' HID class makes for a device whose minidriver registered |
| `system-class` | `HIDCLASS.SYS` in the guest's `SYSTEM32\DRIVERS`, where Windows loads a minidriver's import from, is 23,520 bytes, the size of Windows 98 SE's own (4.10.2222); a build of the stand-in is over 47,000. The size alone is read, and of the file, not the image in memory: that Windows' own class served both devices is inferred from it and from the rig putting no HID class on the guest |
| `no-status-record` | the reader's whole output is that neither `\\.\RdcuHidClass` nor rdc-winwdm's gateway is there, `ERROR_FILE_NOT_FOUND` for each: `HS tried direct 2 gate 2`, `HS absent 2`, `HS END` |

Choose a device, hardware id and service appropriate to the package and guest.
The example supplies the device only; successful binding depends on that
package's models and the guest's available class framework.
