# tests/guests/midi

Readings of `rdcumidi.sys` for lone MIDIStreaming and `rdcuaud.sys` for AudioControl functions (design records 0020 and 0050), on an installed Windows: the INF staged and its driver bound, a USB MIDI 1.0 loopback plugged over usbredir, and notes, a stopped transfer and a surprise removal read through WinMM. Every run is an emulator reading and is recorded as one (`AGENTS.md`, "How work is done"). Nothing of rdc-winwdm or rdc-usb-windows is tracked here: the guest machinery is imported from a checkout of rdc-usb-windows, as the class rig at `tests/guests/winwdm` does.

## Files

| File | What it does |
|---|---|
| `run_midig.py` | One reading on one guest (`leg`), a finished reading's checks again (`check`), the host-only self-test (`selftest`), and the definition-only leg matrix (`definitions`). Written new |
| `mididev.py` | The device: a USB MIDI 1.0 loopback exported to QEMU over localhost usbredir, in one of four shapes (`--shape`; see Step 7 below): `lone`, the default, one interface, class 01 subclass 03 protocol 00, one bulk IN and one bulk OUT endpoint, one cable each way; `umtab`, a real class-compliant device's shape, the captured set `umtab`'s own bytes (an audio control interface 0 before the MIDIStreaming interface 1, 0582:0168); every OUT echoed on the IN. It holds a bulk OUT when the rig's marker SysEx arrives, until the cancel that ends the guest's STOP; the trace records the hold, the cancels and the disconnection. Written new |
| `midicheck.py` | Every check, as pure functions over the texts a reading gives: the guest's `G` lines on COM1, the model's trace and the host's own record. Written new |
| `test_midicheck.py` | The host test of `midicheck.py`: a made-up reading for each system, each line taken away in turn, then altered copies that must each fail. Run by `selftest` too |
| `test_mididev.py` | The host test of `mididev.py` over a fake connection: the descriptors, the framing, the echo, the held OUT and its cancellations. Run by `selftest` too |
| `midigd.c` | The guest program: the ports listed, the started devnode with its NT service or, on 98 SE and ME, its `NTMPDriver` read, a note out and a note in, a SysEx the device holds and the STOP that ends it, a system standby with an input transfer pending and a note on the same streams after it, and a surprise removal with the streams open. Each line starts `G ` and goes to COM1. Built for x86 only, XP x64 included (under WOW64). Written new |
| `midiinst.c` | The installer: `stage` (`SetupCopyOEMInfA`) and `install` (one INF's first model installed on the device by hand: the class-driver list built over that INF, the first model selected, then `DIF_INSTALLINTERFACES` and `DIF_INSTALLDEVICE`, in that order, so the INF's interface section is applied before the device starts), apart from `midigd.exe` so that Windows 98 SE, which lacks `SetupCopyOEMInfA`, can still load the guest program. Built x86 for 2000 and XP x86 and native amd64 for XP x64, where WOW64 refuses `DIF_INSTALLDEVICE`. Written new |
| `build-midigd.cmd` | Builds `midigd.exe` with MSVC 6.0, console subsystem 4.0, so that Windows 98 SE, 2000 and XP run it. Its SetupAPI imports are the six functions Windows 98 SE's `setupapi.dll` exports (`SetupDiOpenDevRegKey` reads 9x's `NTMPDriver`); `SetupCopyOEMInfA` is not one, which is why it is in `midiinst` |
| `build-midiinst.cmd` | Builds `midiinst.exe` with MSVC 6.0 and `midiinst64.exe` with the Windows Driver Kit 7.1's amd64 compiler |

## The package

`--pkg` names a folder holding the shape's driver and class INF: `rdcumidi.sys` and `rdcumidi.inf` for `lone` and `ump`; `rdcuaud.sys` and `rdcuaud.inf` for `umtab` and `combo`. Umtab also needs the manufacturer set's `rdcumidm.inf`, which binds that function to `rdcuaud.sys` (record 0050, section 18). Each package needs a freshly built `midigd.exe`, including its `ump` command and audio-driver wait/service support, and the installer for the system: `midiinst.exe` for 2000 and XP x86, `midiinst64.exe` for XP x64. Windows 98 SE and ME run neither installer and copy the INF themselves. The leg reads the installer's `IMAGE_FILE_MACHINE` before booting and refuses the wrong architecture. `result.json` records the shape and the SHA-256 of each package file; `check` uses the saved shape for its driver expectation. Old records without a shape keep the legacy lone expectation.

`midiinst` is a separate program because Windows 98 SE's `setupapi.dll` does not export `SetupCopyOEMInfA`: as a static import in `midigd.exe` it would stop the program loading on 98 SE, before any reading. The five SetupAPI functions `midigd.exe` does import (`SetupDiGetClassDevsA`, `SetupDiEnumDeviceInfo`, `SetupDiGetDeviceInstanceIdA`, `SetupDiGetDeviceRegistryPropertyA`, `SetupDiDestroyDeviceInfoList`) are all in that DLL's exports. XP x64 gets the amd64 build because `SetupDiCallClassInstaller`'s `DIF_INSTALLDEVICE` is refused under WOW64 (Microsoft's requirements for that call).

## The device

`mididev.py` is written for this rig. usb-wdm-free's `midiemu.py`, the model design record 0017 names, is not one of the files that arrived in `candidate/usb-wdm-free/midi` (that folder holds the core's files only). What the rig uses instead is the same device shape: the one-cable MS-interface descriptor fixture that usb-wdm-free's `umtest.c` carries, which its `midiemu.py` calls the "lone" profile. The usbredir framing follows `candidate/usb-wdm-free/usbcom/acmemu.py` (same licence and author). A reading made with usb-wdm-free's own model would be another model, the same checks.

The `umtab` shape (design record 0020, section 9.4) presents the captured set's device and configuration descriptors as `tests/host/captured` holds them: vendor and product 0582:0168, an audio control interface 0 with no endpoint and the MIDIStreaming interface 1 with bulk OUT 0x02 and IN 0x81, one cable each way, full speed only; its strings are the rig's own, as the set holds no string's text. Windows' composite parent makes one function of the two interfaces, `USB\VID_0582&PID_0168&MI_00`, with the audio control interface's compatible ids, as it does for the real device: `rdcumidi.inf`'s class line does not reach it, and the manufacturer set's `rdcumidm.inf` binds it by that id, now to `rdcuaud.sys` (record 0050, section 18); the rig selects that audio package and checks that driver for this shape. The `lone` shape stays for the class line.

The model is started by the rig for each boot that plugs it, listens on `QMP port + 3`, and writes its JSON lines to `<run>\<system>\midi.jsonl` (a new file for each model, so one connection's trace is not read as another's: QEMU numbers its packets per connection). QEMU's `usb-redir` device is added over QMP when the guest's leg asks (`E0 WANT plug midi`), taken away at `E0 WANT unplug midi`. QEMU's monitor takes one client at a time and the screen watcher uses it too, so each of the plug's and the removal's commands is asked again, every 3 s up to ten times, while the monitor refuses the connection; a refused connection ran nothing.

## The cases

`run_midig.py leg --system 98se|me|2000|xp|xp64 [--shape lone|umtab|combo|ump]`. With `--shape umtab` every case below waits for and shows the function `USB\VID_0582&PID_0168&MI_00` in place of the class line, and `rdcumidm.inf` is copied (98 SE) or staged (2000) after `rdcuaud.inf`; on XP the id is given `rdcuaud.inf`'s model by hand, as the class line's device is. The machine is rdc-usb-windows's reading E0 profile (`run_e0.py`): an overlay over `--base` (only read), the E0 poller on the medium, one phase per cold start, COM1 read by the host and the screen answered. Its own: the controller (`piix3-usb-uhci` by default, `usb-ehci` with `--controller ehci`), the usbredir device, the guest batch file and the host's answers.

- `2000`: the INF staged with `SetupCopyOEMInf` in phase 1 by `midiinst.exe` (`G STAGE ok=1`), the device plugged in phase 2 and Windows' class match bound it (`USB\Class_01&SubClass_03&Prot_00`), a restart, then in phase 3 the ports, a note out and a note in (`G LOOP`), a SysEx the device holds and the STOP that ends it (`G STOP`), and a surprise removal with an input stream open (`G HOLD`). The base is installed under `acpi=off` (Standard PC), so the standby is not read there: `G POWER acpi=0 s3=0` and the power check is `not_read` with its reason.
- `98se`, `me`: the INF copied into the INF folder (98 SE has no `SetupCopyOEMInf`), the driver bound from the INF's [Manufacturer] line, then the same readings; `midigd.exe` loads there because the NT-only staging and install are in `midiinst.exe`, not in it. The INF's line is decorated (`Models,NTx86.5.1,NTamd64`); whether 98 SE accepts it is the reading, and it is not read yet (the leg is written, no reading exists). 98 SE registers no service: the INF's `Loader9x` section writes `DevLoader` and `NTMPDriver` under the devnode's own driver key, so the installation is the started devnode whose `NTMPDriver` is the expected shape's driver (`rdcumidi.sys` or `rdcuaud.sys`) (the `G DEVICE ... ntmp=` line), and no service query is made there.
- `xp`, `xp64`: the device bound by hand (`midiinst install`, `midiinst64.exe install` on xp64, over the INF's decorated model, the manual id), the INF not staged (the `inf-staged` check is `not_read` with its reason), then the same readings and, the base having ACPI, a standby with an input stream open and its request pending at the device, the cancellation of that request as the device leaves D0, and a note on the same open streams after the resume (the `G POWER armed=`, `G POWER marked=`, `G POWER resumed` lines). The boundary that request is read against is the device's own: before it asks for the wake, the guest sends the power SysEx `F0 7D 52 50 F7`, which the model answers, neither echoes nor holds, and logs as `power_mark` in its trace, so the cancellation is bound to the request held before it in the order the device saw them, however late the host reads the guest's line (the host's own count when it read it is kept as a note only). A transfer whose bytes end in a beginning of that SysEx has its echo kept until the next transfer shows what it is. `xp64` needs the amd64 package and the amd64 installer, and, if the image requires it, a test-signed driver. The leg is written, not read yet.

## A real device

`--device umone` plugs the Roland UM-ONE mk2 (`0582:0168`) by QEMU's `usb-host` in place of the model, on the controller the leg names (`uhci`, `ohci`, or `ehcic`: ICH9's EHCI with its UHCI companions, which take a full speed device). The leg requests one plug per start. A request made within 300 s of the last attach waits until 301 s have elapsed, including across boots. At 300 s or later the rig can attach immediately. While waiting, the rig checks COM1 and QEMU every two seconds. A COM1 poweroff or end marker (`E0 POWEROFF`, `E0 END` or `G END`), or QEMU exit, stops the pending attach. The 900 s COM1 silence limit applies to the boot as a whole. Under design record 0017, section 5.1, a watcher that reads QEMU's error output every 2 s and, on any libusb line other than `libusb_kernel_driver_active: -12 [NOT_SUPPORTED]`, takes the device away, ends QEMU and allows no further start (the row `host-libusb`). A real USB MIDI 1.0 device has an AudioControl interface before its MIDIStreaming one, so Windows makes one function of them whose ids are the AudioControl interface's and the INF's class line does not match it: the leg first shows what the class line finds and the device tree, then installs the INF's model by hand on `USB\VID_0582&PID_0168&MI_00`. Windows 2000 is the exception: its own install of `usbaudio.sys` at the function's first plug stops the guest (`docs/issues/midi-real-device-function.md`), so no install by hand can follow it. On 2000 the real device's leg always takes the `umtab` package, `--standalone` or not: `rdcuaud.sys`, `rdcuaud.inf` and `rdcumidm.inf`, with `rdcumidm.inf` alone staged in phase 1, before the first plug (record 0020, section 9.2, question 1150), and `rdcuaud.inf` kept out of the INF folder, since its audio control class line would match the function's compatible id too; so the plug itself binds the function by its id to `rdcuaud.sys` (record 0050, section 18); the class line and the tree are still shown, no install by hand is made, and the checks require the `rdcuaud` service started and its ports listed. A package copy or stage failure stops the run before the first plug. On new runs, `result.json` saves the real device's install mode. The automatic install check compares the staged OEM INF name with `InfPath` and verifies `MatchingDeviceId` on the function's driver key using `midigd.exe binding`. Rebuild `midigd.exe` for this reading. With no DIN loopback cable nothing comes back: the note-in, the held OUT of the STOP and the model's power boundary are not read; the notes going out (`loop-out`), the install, the ports and the removal are. 98 SE is refused (no install by hand there). A capture of each start is kept as `usbhost-<start>.pcap`.

For the F5 standalone reading (design record 0062), build
`scripts/build-midi.ps1 -LogE9` and use its x86 image and class INF with
`midiinst.exe` and `midigd.exe` in the package. Run the leg with
`--device umone --standalone` on Windows XP (on 2000 the leg takes the
`umtab` package, as above). The real-device legs
enable verbose SetupAPI and save the install and cold-plug snapshots in
`logs/setupapi-install.txt` and `logs/setupapi-cold.txt`. The host keeps
the per-boot `debugcon-<start>.log` and lists the standalone driver's
start lines in `result.json`.

## Running it

```
tests\guests\midi\build-midigd.cmd <MSVC 6.0 folder> <output folder>
tests\guests\midi\build-midiinst.cmd <MSVC 6.0 folder> <output folder>
tests\guests\midi\build-midiinst.cmd <WDK 7.1 folder> <output folder> amd64
python tests\guests\midi\run_midig.py selftest --windows <rdc-usb-windows>
python tests\guests\midi\run_midig.py leg --system 2000 --base <disk> --pkg <folder> ^
    --e0cm <E0CM.EXE> --run <folder> --qemu <qemu-system-i386> --windows <rdc-usb-windows>
python tests\guests\midi\run_midig.py check <run folder>\2000
```

`--port` is QMP's port, VNC's the next one and the model's that plus 3; without it the environment's `GUESTQ_PORTBASE`. A reading starts from a new `--run` folder, writes into `<run>\<system>` (the E0 files, the serial logs, the model's trace, `result.json`) and deletes the overlay and the medium image at the end. Exit codes: 0 every check passed or was not read and the reading ended; 1 a check failed; 2 the reading did not end with no check failed; 4 a file missing or the run folder not empty.

`selftest` starts no guest: it checks each guest batch file, for each shape, (ASCII and CRLF, every `goto` to a label there, the files it runs, the host requests, the installer each system runs, the install and the end), the package's file list for each system, the `IMAGE_FILE_MACHINE` reader, the QEMU arguments of the 2000 leg, and the real-device attach timing and cancellation. It also runs `test_mididev.py` and `test_midicheck.py`.

## Step 7: shapes and leg definitions

Record 0050, section 20 implements section 14 step 7. `combo` has
AudioControl 0, AudioStreaming 1 (idle alternate 0 and PCM alternate 1:
stereo, 16-bit, 48 kHz, synchronous isochronous OUT 03h, 192 bytes per
frame) and MIDIStreaming 2 (bulk OUT 01h, IN 82h, one cable each way).
The AC collection names both streaming interfaces. This leg reads MIDI;
it does not run audio streaming or measure PCM samples.

`ump` keeps the lone MIDI 1.0 interface at alternate 0 and adds USB MIDI
2.0 alternate 1 (bcdMSC 0200h), the same bulk endpoints, and GTB id 1,
one bidirectional group 0. Interface GET_DESCRIPTOR 26h, index 1, returns
the GTB header and block. Endpoint discovery announces UMP 1.1, MIDI 2.0
only, no JR timestamps and one static active function block, Rig (RDC).
Function block discovery returns its group range and name. UMP words use
USB little-endian order. Data messages echo unchanged; SysEx7 drives the
same STOP, power and removal checks as the legacy shapes.

For `ump`, phase 2 is a provisioning plug in MIDI 1.0 mode. After install,
`midigd ump <hwid>` writes DWORD `RdcUsbMidiUmp=1` to the devnode's driver
key and reads it back (`G UMP setting=1 ok=1`). Failure prevents phase 3.
The cold plug of phase 3 starts with that setting already in the key.
The checker requires both readback and alternate-1/GTB/endpoint/function
block discovery evidence from that reading's model trace. A note through
alternate 0 cannot stand in for a UMP reading. The package INFs keep their
default zero. Rebuild the guest helper before a later reading.

`python tests/guests/midi/run_midig.py definitions` prints JSON definitions
only. Native cells cover 98 SE, ME, 2000 and XP, every shape, on `uhci`,
`ohci`, `ehci` and `ehcic`. Use companions (`ehcic`) for a full-speed EHCI
reading. The existing XP x64 leg remains selectable with its native
installer. This backend has no xHCI leg. All listed cells still need an
installed base and package supplied by the final reading round.

95 RTM, OSR2 and OSR2.5 and NT 3.1, 3.50, 3.51 and 4.0 have definitions
for UHCI, OHCI, EHCI and xHCI, marked not runnable until rdc-winwdm's wave
and MIDI driver for programs is merged. They name WINWDM.386 or
WDMHOST.SYS; NT installs hosted drivers through HOSTCTL.EXE, not an INF.
The final round supplies those hosts and their program drivers before
these definitions can become readings (record 0050, section 4.5).

No guest or leg was run for step 7 here. Python results belong in
[the rig test record](../../../docs/testing/midi-rig-shapes.md); counts
are left for the lane. The lane's host-only commands, from the repository
root, are:

```
python tests/guests/midi/test_mididev.py
python tests/guests/midi/test_midicheck.py
python tests/guests/midi/run_midig.py selftest
python tests/guests/midi/run_midig.py definitions
```
