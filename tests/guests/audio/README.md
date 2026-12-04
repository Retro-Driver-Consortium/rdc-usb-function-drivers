# tests/guests/audio

Readings of `rdcuaud.sys`, the audio core's PortCls front end (`src/class/audio`, design record 0043, section 12; roadmap task 7.10), on an installed Windows with a real USB Audio 2.0 device passed by QEMU's `usb-host`: the INF staged, its model installed on the device's audio function, the wave devices listed, one recording and, unless the leg is capture-only, one tone. Every run is a reading on an emulator machine with a real device passed through, and is recorded as one (`AGENTS.md`, "How work is done"). Nothing of rdc-winwdm or rdc-usb-windows is tracked here: the guest machinery is imported from a checkout of rdc-usb-windows, as the webcam rig at `tests/guests/video` does.

## Files

| File | What it does |
|---|---|
| `run_audg.py` | One reading on one guest (`leg`), a finished reading's checks again (`check`), and the host-only self-test (`selftest`). Written new |
| `audcheck.py` | Every check, as pure functions over the guest's `G` lines on COM1 and the host's own record. Written new |
| `audmodel.py` | The checks added for a QEMU model device (`--device badd` or `uac3`): the binding, the mixer's controls and sets, the model's logged requests, the tone's level and frequency in the file of each plug, the unplug and replug, the recordings. Written new |
| `test_audmodel.py` | The host test of `audmodel.py`: a made-up reading that passes every row and altered copies that must each fail. Run by `selftest` too |
| `test_audcheck.py` | The host test of `audcheck.py`: a made-up reading for each system and direction, each line taken away in turn, then altered copies that must each fail. Run by `selftest` too |
| `audgd.c` | The guest program: the device's devnodes and KS interfaces, the 98 SE system audio registration, a wait for a driver's devnode, the wave devices by name, one recording and one tone through WinMM. Each line starts `G ` and goes to COM1. Written new, its device part the webcam rig's |
| `build-audgd.cmd` | Builds `audgd.exe` with MSVC 6.0, console subsystem 4.0, for Windows 98 SE, 2000 and XP |
| `test_setup98.c` | Host fixture for the wizard controls and actions. Build and run it with `build-audgd.cmd <MSVC 6.0 folder> <output folder> test` |

## The package

`--pkg` names a folder holding `rdcuaud.sys` and `rdcuaud.inf` (the `x86` folder of `scripts/build-aufe.ps1`, the INF's `DriverVer` date filled in), a freshly built `audgd.exe`, and per system: a freshly built `midiinst.exe` (from `tests/guests/midi`, for `SetupCopyOEMInf` and the install by hand) on XP; `rdcuehci.sys` and `rdcuehci.inf` (rdc-usb-windows's EHCI driver) on 98 SE. `result.json` records the SHA-256 of each file.

## The device and the controller

The device is a real one, by its vendor and product ids only (`--device x4`: the Creative Sound Blaster X4, `041E:3278`), on one EHCI with no companions, root port 1: QEMU's `usb-ehci` on XP and `ich9-usb-ehci1` on 98 SE, a capture of its traffic (`pcap=`) for each start that plugs it. QEMU's isochronous settings are left at their defaults: design record 0017, section 5.1, rule 3 forbids `isobsize=1` on a high speed isochronous OUT endpoint passed through. XP drives the EHCI with its own `usbehci.sys`. 98 SE has no EHCI driver of its own, so the controller is left off the machine for the set-up start and the first phase, and its first wizard then finds `rdcuehci.inf`. The 98 SE base must not hold NUSB (use `w98se-nonusb.qcow2`; the base of the failed readings had 3.3e, whose `USB2.INF` names `usb-ehci`'s ICH4 id 8086:24CD, and later NUSB names 8086:293A outright): NUSB's INF carries `PCI\CC_0C0320`, `rdcuehci.inf`'s only id, at the same rank, so on a base with it the wizard installed `usbehci` and `rdcuehci` never started (`docs/testing/x4-passthrough.md`, last section). `--cdrom` attaches the 98 SE CD, which supplies inbox WDM audio and other Windows files if Setup asks for them. Windows 2000's base stops at boot on `usb-ehci` (its `usbhub20.sys` is not found), so 2000 is not a system of this rig.

## The cases

`run_audg.py leg --system xp|98se [--direction rec|both]`.

- `xp`: phase 1 enables verbose SetupAPI logging and stages the INF (`midiinst stage`). Phase 2 plugs the device, waits 60 s, and installs the INF's model by hand on `USB\VID_041E&PID_3278&MI_03`, the UAC2 function (record 0061). It waits for `rdcuaud` started, lists the wave devices, records 5 s, then (`both`) plays 5 s of a 1 kHz tone at about -24 dBFS.
- `98se` checks the guest helper's setup capability and stages the INFs and images in phase 1. Phase 2 waits for
  `rdcuehci` after the controller's wizard. Phase 3 plugs the X4 once,
  and the native wizard finds `rdcuaud.inf`. After its driver starts
  and the hardware dialogs clear, fresh WinMM processes poll for both
  RDC wave directions for up to 60 s. If they are missing and setup
  is quiet, the poller closes and Windows shuts down for one restart.
  The rig boots the same overlay in a new QEMU process and waits
  for WDMAud registration and for setup dialogs to clear before
  reattaching the X4. The guest helper finishes the successful audio wizard
  and can dismiss the native X4 auxiliary or no-driver pages. An uncleared
  dialog fails the setup check with its title and a best-effort screenshot.
  Record and play require both RDC wave directions.
  The host allows five minutes for the install boot to shut down.

On 98 SE, `serial-b3.log` and, if needed, `serial-b4.log` record the
stack before the plug and after driver start, including the 98 SE driver key's
`NTMPDriver`, the KS interface links and proxy metadata, and the WinMM
counts. The copy prompt is offered the base CAB folder and, with
`--cdrom`, the matching CD. The stack probe records Setup's SourcePath
and the registry value query results.

For XP binding, `serial-b2.log` has the hardware and compatible IDs,
installed INF and matching ID, service, and problem code before install,
immediately after, and after the start wait. `logs/setupapi.txt` carries
XP's candidate ranks, wizard choices, and install errors. Compare the
MI_03 entries with the staged INF and the manual install result.

The recording comes first: the tone is the isochronous OUT stream, the direction of the host stop recorded in record 0017, section 5.1. What reached the device's output and what the input carried are not judged (nothing is connected), and each stream's time in the guest is recorded, not judged.

## The xHCI capture legs

Both legs use `--direction rec` with `qemu-xhci` (four USB 2.0
ports, no SuperSpeed ports). They save the USB host trace and packet
capture. The guest must report its controller started before it asks
for the plug.

- XP SP3 with `--host-stack rdc-xhci` adds `rdcuxhci.inf`,
  `rdcuxhci.sys`, `rdcuhlpr.sys` and rdc-usb-windows's `rdcudev.exe`
  to the XP package. An install boot binds the QEMU controller by
  PCI ID. On the cold boot, the controller and its root hub must be
  started before the plug. The rig uses Have Disk for the root hub
  and the X4's composite parent if either needs binding and checks the
  parent before starting the RDC Audio install. The EHCI controller is absent.
- 98 SE with `--host-stack xhci98` uses `xhci98.inf` and
  `xhci98.sys` from xHCI98's 98 SE package, `uac2wdm.inf` and
  `uac2wdm.sys` from the usb-wdm-free UAC 2.0 control, and
  `audgd.exe`. The native wizards install the drivers. The capture
  requires the Sound Blaster X4 WinMM input from that control. Its
  capture can wait up to 210 s because the earlier control took
  about 95 s for 3 s of audio.

Add `--check` to a leg to check its staged inputs and QEMU arguments
without starting a guest.

## The host's watches

From the plug on, every 2 s: any libusb line in QEMU's error output other than `libusb_kernel_driver_active: -12 [NOT_SUPPORTED]` (counted apart), or the guest's COM1 unchanged for 60 s while its tone is outstanding (a `G PLAY begin` with no `G PLAY end` after it; the program prints a progress line every 5 s while it plays), takes the device away (`device_del`), ends QEMU and fails the reading; no further start is made.

## Running it

```
tests\guests\audio\build-audgd.cmd <MSVC 6.0 folder> <output folder>
tests\guests\midi\build-midiinst.cmd <MSVC 6.0 folder> <output folder>
python tests\guests\audio\run_audg.py selftest --windows <rdc-usb-windows>
python tests\guests\audio\run_audg.py leg --system xp --direction rec --base <disk> --pkg <folder> ^
    --e0cm <E0CM.EXE> --run <folder> --qemu <qemu-system-i386> --windows <rdc-usb-windows>
python tests\guests\audio\run_audg.py check <run folder>\xp
```

`--port` is QMP's port, VNC's the next one; without it the environment's `GUESTQ_PORTBASE`. A reading starts from a new `--run` folder and deletes the overlay at the end. Exit codes: 0 every check passed or was not read and the reading ended; 1 a check failed; 2 the reading did not end with no check failed; 4 a file missing or the run folder not empty.

## A QEMU model of USB Audio 3.0

`run_audg.py leg --device badd|uac3 --system 98se|xp|1064pc --qemu <QEMU with usb-uacx> [--qemu-dll <its DLL folder>] [--qemu-share <its data folder>]` reads `rdcuaud.sys` against QEMU's `usb-uacx` model of a USB Audio 3.0 BADD function (`badd`) or a full 3.0 function (`uac3`) in place of a real device, on the same EHCI as the X4 legs (Windows 10 x64, `1064pc`, uses its EHCI too and the amd64 package signed by `tests/guests/signing`: `rdcuaud.sys`, `rdcuaud.inf`, `rdcuaud.cat`, `rigtest.cer`, `audgd.exe`, `midiinst64.exe`). The audio back end is QEMU's `wav` file, one for each plug; after the recording and the tone the guest mutes and unmutes the mixer between two tones, sets two volumes, plays 8 s while the host unplugs the model, plugs it again, and records and plays once more (`audmodel.py` judges all of it). Design record 0090 and `docs/testing/audio-uac3-guests.md` say what it read.
