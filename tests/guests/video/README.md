# tests/guests/video

The native capture rig `run_vidg.py` stages `rdcuvdu.sys` (`src/class/video`,
design record 0044), plugs a real camera through QEMU `usb-host`, and reads
a few raw frames in the requested FourCC through KS. The viewer rig below reads the Video for
Windows path with a real or simulated camera and has a picture-only leg.
For a real camera, design record 0017, section 5.1 applies: one plug,
no loops, one short capture, and the host libusb lines decide. The guest
machinery comes from an rdc-usb-windows checkout as in `tests/guests/midi`.

## Files

| File | What it does |
|---|---|
| `run_vidg.py` | One reading on one guest (`leg`), a finished reading's checks again (`check`), and the host-only self-test (`selftest`). Written new |
| `vidcheck.py` | Every check, as pure functions over the guest's `G` lines on COM1 and the host's record. Written new |
| `test_vidcheck.py` | The host test of `vidcheck.py`: a made-up reading for each system, each line it rests on taken away, and altered copies that must each fail. Run by `selftest` too |
| `vidgd.c` | The guest program: `show` (the camera's devnodes and the one `rdcuvdu` runs), `find <driver> <seconds>` (a started devnode whose NT service, or on 98 SE whose `NTMPDriver`, is that driver), `install` (setup files and bindings), `ksprobe` (open the RDC capture filter), `vfw` (the Video for Windows drivers listed, none opened), `ks <w> <h> <frames> [fourcc]` (the capture). The KS part follows usb-wdm-free's `src/video/uvc98/m1cap.c` (same licence and author), rewritten as a console program that opens only the capture filter whose devnode runs `rdcuvdu`, so the camera's microphone under another driver is never opened. Each frame's line gives its size, an FNV-1a of its bytes, the zero bytes and the luma's least, greatest, mean and count of values; the first frame's luma is sent as 40 by 30 samples, which the host keeps as `frame1-luma-40x30.pgm`. Written new |
| `build-vidgd.cmd` | Builds `vidgd.exe` with MSVC 6.0 and the Windows 2000 DDK's `ks.h` and `ksmedia.h` (ahead of VC98's older `ks.h`), console subsystem 4.0 |
| `run_view.py` | Viewer guest leg, host preflight, saved evidence check and selftest |
| `viewcrash.py` | QMP shutdown monitoring, NT crash setup and crash screenshots |
| `resolve_sel.py` | Offline Win16 selector lookup from a 9x shutdown spin capture |
| `viewcheck.py`, `test_viewcheck.py` | Viewer evidence checks and host tests |
| `camsim_big.py`, `camsim_path.py`, `test_camsim_big.py` | Large-configuration camera wrapper, shared simulator lookup and host tests |
| `read-copy-prompt.ps1`, `make-view-pictures.ps1` | Copy prompt OCR and generated reference pictures |

## Native capture reading

### The package

For `run_vidg.py`, `--pkg` holds the camera driver and INF from the
rdc-usb-windows package and `vidgd.exe`. Add `midiinst.exe` on 2000
and XP, or `rdcuehci.sys` and `rdcuehci.inf` on 98 SE. The run records
the package SHA-256 hashes in `result.json`.

### The machine and the controller

rdc-usb-windows's reading E0 profile for the system, with one QEMU `usb-ehci` and no companions in place of its `qemu-xhci`: the camera is a high speed device, and an EHCI is the guest's own way to it on these systems.

- `2000`: Windows' own `usbehci.sys`. `rdcuvdu.inf` can match a video function or the compatible IDs of the VideoControl interface. A per-interface split that hides VideoStreaming from the bound device prevents the RDC driver from starting (record 0044, section 2).
- `xp`: Windows' own `usbehci.sys` and, on UHCI, `usbuhci.sys`. XP SP2 and later can group the camera's interfaces by interface association through `usbccgp.sys`. XP RTM and SP1 lack that support. The package is the same as on 2000.
- `98se`: 98 SE has no EHCI driver of its own; rdc-usb-windows's `rdcuehci.sys` is staged in phase 1 with the controller left off the machine, so that its first Add New Hardware wizard (phase 2, walked by the reading E0 watcher) finds `rdcuehci.inf`. That driver's own composite split follows the interface association, so `rdcuvdu.inf`'s video function id (`USB\Class_0E&SubClass_03&Prot_00`) binds the video function. The camera's microphone gets 98 SE's own `usbaudio.sys` from its class match; no sound is played or recorded.

`--controller uhci` puts QEMU's `piix3-usb-uhci` (full speed) in place of the `usb-ehci`, for a leg whose reading is the camera's behaviour on a UHCI: QEMU rejects a 480 Mb/s device on a full speed port, and that rejection is read from its error output and shown (`usb_speed_mismatch`). On 98 SE the package is unchanged but `rdcuehci` is not used on the UHCI (both RDC EHCI waits are omitted); 98 SE's own UHCI driver binds the controller. XP and 2000 use their own drivers. `--controller ehci` is the default.

The camera is added once by QMP `device_add` (`usb-host`, its vendor and product ids, the controller's port 1, `pcap=` a capture file) when the guest asks (`E0 WANT plug brio`). From the plug on, the host reads QEMU's error output every 2 s: the line `libusb_kernel_driver_active: -12 [NOT_SUPPORTED]` is counted apart; any other libusb line takes the camera away, ends QEMU, allows no further start and fails the `host-libusb` row.

### The phases

- `2000`: 1, the package copied to `C:\VIDPKG`, the image into `drivers`, the INF staged; 2, the camera plugged, the driver's start waited for (7 min at most), `show`, `vfw`, the capture, END.
- `xp`: phase 1 checks for `usbvideo.inf` in the Windows INF folder. If present, the leg stops before staging or plugging the camera, following record 0044. Use `--allow-inbox-uvc` to stage the RDC INF explicitly on the disposable XP test overlay. The phases then follow `2000`.
- `98se`: 1, stage the INFs and images with EHCI absent. 2, attach EHCI
  and wait for `rdcuehci` on EHCI. UHCI uses the inbox controller driver. If the wait fails, the leg reports
  `G EHCI start=failed; Brio plug withheld` and ends without `G END`.
  3, plug the camera, wait for its driver, run `show`, `vfw` and capture,
  then report `G END`. Every phase after the first prints `E0 PHASE 2`,
  so the watcher declines restart questions.

The capture: the requested raw FourCC and size (`--size`, 160x120 by default, the camera's smallest) looked up in pin 0's ranges, the driver's data intersection for it, `KsCreatePin` (priority subclass 1), ACQUIRE, PAUSE, RUN, `--frames` reads (3 by default, at most 10, 30 s each, a read that does not end cancelled), STOP and the closes.

### The checks

`stage`, `controller-driver` (98 SE), `install` (a started devnode runs `rdcuvdu`), `camera-nodes`, `filter` (the capture filter of `rdcuvdu`'s devnode opened), `ranges` (the size advertised in the requested raw format), `intersect` (the size, bits, FourCC and sample size for the requested format), `pin`, `frames` (each read full), `content` (each frame not all zero, with a luma spread and 8 or more luma values; the first frame's luma samples present), `close`, `host-libusb`, `end`. `mjpeg` is not read: MJPEG ranges are counted, no MJPEG frame is read.

The probe accepts YUY2 (default), UYVY, NV12, I420, M420 and Y800.
The tracked Brio 100 setup offers YUY2 and MJPEG. Other raw codes need a
camera or model that advertises them. MJPEG frames, processing-unit
controls, VFW and DirectShow drawing, and removal are outside this run.

### Running it

```
tests\guests\video\build-vidgd.cmd <MSVC 6.0 folder> <Windows 2000 DDK folder> <output folder>
python tests\guests\video\run_vidg.py selftest --windows <rdc-usb-windows>
python tests\guests\video\run_vidg.py leg --system 2000|98se|xp [--controller ehci|uhci] --base <disk> --pkg <folder> ^
    --e0cm <E0CM.EXE> --run <folder> --qemu <qemu-system-i386> --windows <rdc-usb-windows> --size 160x120 [--fourcc YUY2|UYVY|NV12|I420|M420|Y800]
python tests\guests\video\run_vidg.py check <run folder>\2000
```

`--port` is QMP's port, VNC's the next; without it the environment's `GUESTQ_PORTBASE`. A reading starts from a new `--run` folder and writes into `<run>\<system>` (the E0 files, the serial logs, QEMU's error output, the `usb-host` capture, `result.json`, the luma picture), deleting the overlay at the end. Exit codes: 0 every check passed (or was not read) and the reading ended; 1 a check failed; 2 the reading did not end with no check failed; 4 a file missing or the run folder not empty.

`selftest` starts no guest: it checks each guest batch file (ASCII and CRLF, every `goto` to a label there, one plug, one capture at the size asked for, the host requests, the phase lines), the QEMU arguments per start (the EHCI absent from 98 SE's first two starts, present after, and with `--controller uhci` the `piix3-usb-uhci` in its place; no `qemu-xhci`, no device at power-on), the plug's `usb-host` arguments, and runs `test_vidcheck.py`.

For a host test of the raw luma layouts, compile test_vidluma.c with
cl /W4 in the MSVC 6.0 command environment and run test_vidluma.exe.

## Viewer reading

### Recovering a Windows 2000 or XP crash

The setup writes and reads back the small memory dump settings and
disables automatic reboot. Check `host.log` and `result.json` for QMP
monitor status, `SHUTDOWN` reason and QEMU exit status for each boot.
A host-ended power-off also needs the guest's safe-to-turn-off screen.
The rig saves suspected or recognised bugchecks as
`screens/<boot>-bugcheck.png` and retains `disk.qcow2`. The result
includes the STOP text when OCR can read it. An unclassified blue
screen is available as `screens/<boot>-blue-screen.png`.

After the guest exits, open PowerShell in the run folder. Keep the
overlay's backing image in place. With `qemu-img` and 7-Zip on PATH, run
these commands using a new raw image name and output directory.

```powershell
qemu-img convert -f qcow2 -O raw .\disk.qcow2 .\dump-disk.raw
7z x .\dump-disk.raw '-o.\dumps' '-i!WINNT\Minidump\*.dmp' '-i!WINDOWS\Minidump\*.dmp'
Get-ChildItem .\dumps -Recurse -Filter *.dmp
```

7-Zip reads through the XP RTM disk's MBR to the NTFS files. The raw
image can be removed after extraction. An empty listing can mean that
Windows has yet to copy the crash data from the boot-volume page file
to the Minidump directory. For an authorized recovery boot, create a
disposable QCOW2 child of the retained overlay, boot the child with the
camera disconnected, and extract from the child after shutdown. Keep the
original overlay for analysis.

[Microsoft small memory dump documentation](https://learn.microsoft.com/en-us/troubleshoot/windows-client/performance/read-small-memory-dump-file)

### Running the viewer

`run_view.py` uses the E0 setup, phase and dialog machinery and the webcam
rig's Brio plug and libusb stop rule. It waits for the installed
`rdcuvdu` devnode before running the viewer. Each camera leg runs
`RDCUCAM.EXE /list`, one `/test 0 30 C:\VIDPKG\SNAP.BMP C:\VIDPKG\VIEW.TXT`,
then `/view` of the two reference pictures. `--camera brio` plugs the Logitech
Brio 100 once by `usb-host` under the real-device rules in record 0017,
section 5.1. Both rigs set `isobufs=16` and `isobsize=128` as in the
passing NT 4.0 AVStream leg (`avs-brio-nt40-6`) and record them in
`host.log` at attach. `/test` records the format supplied on connection
in `VIEW.TXT`. To explicitly request 160x120 YUY2, use the native KS rig
with `--size 160x120 --fourcc YUY2`.

Frame delivery through QEMU usb-host isochronous passthrough is a rig
limit. In D6 (`viewer-brio-2000inbox-r3`), the Windows 2000 SP4 inbox
EHCI guest committed 640x480 YUY2 on alternate 11 (3 x 1,020 bytes per
125 us microframe). All 23 successful IN completions in the 1.806 ms
burst were empty, and the viewer timed out with zero frames. The
[Sound Blaster X4 capture rig limit](../../../docs/testing/x4-passthrough.md#capture-rig-limit)
records 97347 empty of 100020 successful IN completions. The capture
probe received 259240 of 960000 requested bytes in 50002 ms.
The NT 4.0 AVStream leg captured changing 160x120 YUY2 frames on the
same alternate, with 8,708 of 34,955 IN completions empty. The
[viewer test record](../../../docs/testing/viewer.md#physical-brio-100-through-qemu)
lists the trace artifacts and hashes. A streaming
viewer reading with the physical Brio on real hardware is still owed.

`--camera uvcsim` plugs the model once by `usb-redir`, using this
checkout's historical usb-wdm-free `uvcsim.py` by default. The rig extracts
it under `out/arrival/` from local Git history. For a staged rig outside the
checkout, put `UVCSIM.PY` beside the `video` directory. Existing packages
can also use the original candidate-relative layout.
Keep `camsim_path.py` beside the runner and any copy of `camsim_big.py`.
Use `--model <script>` to supply a model with `Camera` and `yuy2_frame()`
or a launcher with `camera_for()` and `vector()`, as used by the sweep's
G16 camera group. For that option, put `vector-camera.py` in a `sim`
folder and `UVCSIM.PY` in its parent. Both forms accept `--port`,
`--log`, `--h264`, `--speed`, `--uvc`, `--vid` and `--pid`.
The loopback block reserves the assigned port for QMP, the next for
VNC and the third for the simulator. Windows 95, 98 SE, ME, 2000 and XP
use the fourth port for the independent crash and shutdown QMP monitor.

For the large-configuration legs, use `--config-total 2453 --audio-stub`
or `--config-total 8192 --audio-stub`. These options select the tracked
`camsim_big.py` wrapper. The wrapper puts whole vendor descriptors
before a trailing UAC 1.0 microphone function with an empty audio
stream, so the second interface association starts after byte 2,048.
Add `--yuy2-only` for the single-format profile used on 98 SE, ME and XP.
The 8,192-byte leg uses a QEMU build with an endpoint-zero buffer of at
least 8,192 bytes. Point `--qemu-firmware` at its firmware directory if
the build needs an explicit search path.

Host preflight checks the configuration length. The leg requires a
successful full-size USB configuration transfer in `uvcsim.jsonl`.
Before boot, the leg logs the SHA-256 of the model script and its
simulator dependency. The hashes are also saved in `result.json`.

| System | Base disk | Machine and driver path |
|---|---|---|
| 98 SE | `w98se-nonusb.qcow2` | i386 TCG and EHCI. Stage `rdcuehci.sys` and the RDC video INF before the EHCI appears. Use the 98 SE setup CD and the staged 98 SE KS source for wizard file requests. |
| ME | `winme-stock-base.qcow2` | i386 TCG and EHCI. Stage the same RDC EHCI and video drivers and use the ME setup CD and the staged ME KS source. |
| 2000, RDC default | `w2k-sp3.qcow2` | x86-64 QEMU with TCG. Standalone EHCI at PCI 0a.0 from setup. Bind RDC EHCI and stage the video INF, then wait for `rdcuehci` before the plug. |
| 2000, inbox comparison | `win2k-clean.qcow2` | i386 TCG. Restore the USB 2 files from the base's SP4 cabinet. Wait for `usbehci` before the plug. |
| XP | `winxp-rtm-x86.qcow2` | Single-CPU TCG. Stage the RDC EHCI and video INFs with EHCI absent. Wait for the controller before the plug. |
| 95 | OSR2 `disk.img`, staged as `dos-win95-osr2.img` | i386 TCG with IDE media. `--camera none` supplies only the viewer and pictures. Windows 95 has no WDM stream class, so this reading checks the viewer starts, lists the native VfW devices (an empty list is valid), and opens the two reference pictures. If OLE cannot decode JPEG, the record keeps the reason with a NOTREAD row. |

`--pkg` holds `RDCUCAM.EXE`, `REF.BMP` (24x16) and `REF.JPG` (32x24),
plus `rdcuvdu.sys`, `rdcuvdu.inf` and `vidgd.exe` for the camera legs.
98 SE, ME, 2000 in RDC mode and XP also take `rdcuehci.sys` and
`rdcuehci.inf`. For the NT legs, use the EHCI package whose INF includes
`Ehci.CopyOS` for the Windows-source `usbd.sys` copy. If the NT EHCI
files are stored separately, pass their directory with `--ehci-package`.
Both 2000 modes and XP take `RDCUDEV.EXE` and `midiinst.exe` (its
`stage` command calls `SetupCopyOEMInf`). Supply the E0 tool
separately with `--e0cm`. Generate the pictures with
`make-view-pictures.ps1 -Package <folder>`.

For Windows 98 SE and ME, `--cdrom` takes the matching setup ISO and stays
attached through Setup and all three leg boots. Set `--ks-source` to KS98
or KSME for the corresponding system. For 98 SE, open the `WIN98`
cabinet set through `DRIVER20.CAB` and extract the files in `KS98`.
Take `ks.cat` and `kscaptur.cat` from `WIN98\CATALOG3.CAB`. ME has no
catalog entries in its KS INFs. In `WIN9X`, take `ks.sys` from `BASE2.CAB`
and `ksuser.dll`, `ksproxy.ax`, `kstvtune.ax`, `ksxbar.ax`, `kswdmcap.ax`
and `vfwwdm32.dll` from `DRIVER5.CAB`. Take `vfwwdm.drv` from
`DRIVER6.CAB` and `stream.sys` from `DRIVER7.CAB`. The guest reports
where it sees the setup CD. The viewer's 9x watcher tries the package,
loose files, CD and guest cache when Setup asks for a file. If Setup
still asks, the watcher logs the filename, keeps the prompt screenshot
and stops the phase. This path uses English Windows OCR on the host.
The rig uses E0's `copy_prompt` option when present and handles copy
dialogs in a viewer watcher on E0 versions without that option.

The 9x guest records the size and fixed file version of STREAM.SYS,
KS.SYS, KSUSER.DLL and both VfW mapper files before the plug, shortly
after it and after the camera start wait. It reports camera driver
registry values and Configuration Manager status and problem at the
same points. E0 returns any SETUPAPI.LOG, SETUPX.LOG and SETUPLOG.TXT
snapshots, and the final guest probe attempts to open the RDC KS
capture filter. Look in the run's `logs`, serial logs and
`result.json` for these readings. Missing diagnostic evidence is
marked NOTREAD. A later Setup log snapshot passes when it contains a
new entry naming the camera ID or `rdcuvdu.inf` or `rdcuvdu.sys`.

Each Windows 9x boot, including setup, must report a guest-originated
QMP SHUTDOWN and exit with code zero within 30 seconds of the power-off
request. The same receipts are required by the saved result check.
A failed receipt stops the leg and preserves its overlay and logs.
If QEMU is still running 60 seconds after the power-off request, the rig
pauses it and takes one CPU 0 capture before cleanup. The run folder
contains files with the prefix `spin-<boot>-t60-<UTC timestamp>-`.

| Suffix | Evidence |
|---|---|
| `regs.txt` | QMP register text, including GDTR, cached LDTR and CR3 |
| `gdt.bin`, `ldt.bin` | Linear descriptor tables, with an LDT dump when LDTR is non-null |
| `code.bin`, `stack.bin` | 4 KiB each around CS:EIP and SS:SP or SS:ESP |
| `phys-low16m.bin` | The first 16 MiB of physical memory |
| `screen.ppm` | Raw QMP screen dump |

The rig logs saves, skips and failures as they occur. After 27 seconds
it logs a timeout and proceeds to cleanup if the collector is still
running. An in-flight dump can be partial at the deadline and can
still report its outcome if it returns before the process exits. If
QMP cannot pause the guest, the files may reflect different instants.
The shutdown receipt determines the verdict.

To look up a Win16 selector, use files from the same capture. Replace
`PREFIX` with the common filename prefix including its trailing hyphen.

```
python -B tests/guests/video/resolve_sel.py PREFIXregs.txt PREFIXgdt.bin PREFIXldt.bin PREFIXphys-low16m.bin
```

When LDTR is null, omit `PREFIXldt.bin` and pass the registers, GDT
and physical dump in that order.

The default selector is hexadecimal 014F. Use `--selector HEX` to
choose another one and `--offset HEX` when the captured CS:EIP does
not supply the offset. The resolver uses the descriptor tables and
non-PAE page tables to search for loaded NE modules. It identifies
selector matches and descriptor aliases, and reports ambiguity and
missing pages. Resolution depends on the needed pages being present
in the physical dump and on the guest using the documented Windows
95 loaded NE layout. Check the module link and loaded segment record
layout against the first real Windows 98 SE capture before relying on
the reported ownership.

On 2000, `--controller-2000 rdc` is the default. The RDC driver
supplies the root hub and composite parent. The RDC leg uses the
standalone installer profile: i440FX with ACPI off, one Pentium III
with APIC disabled, 512 MiB, Cirrus VGA, local-time RTC and primary
IDE disks. EHCI stays present through setup, binding and capture.
Allow at least two minutes before attempting the SP3 logon, then
wait for a still screen and answer the recognised logon or restart
prompt. Setup allows up to 16 cold starts and requires the E0 SETUP OK
receipt. Poller boots can retry before E0 BOOT. Each start keeps its
own serial log and screenshots. On the first poller boot,
`midiinst.exe stage` stages the EHCI INF, then `RDCUDEV.EXE update`
forces the update on the standalone controller's PCI hardware ID.
The camera INF is staged after the update succeeds. Select
`--controller-2000 inbox` and supply `--restore-usb2` with a batch file
that expands `usbd.sys`, `usbehci.sys`, `usbport.sys` and `usbhub20.sys`
from the SP4 cabinet for the inbox comparison. The inbox poller
verifies all four files on its EHCI boots.

The local launcher enables `--sp3-warm-restart` for RDC EHCI. On the
recognised SP3 logon DLL dialog it permits one guest reset in the
current QEMU process and keeps a separate warm logon capture. It then
restores the usual reboot action. A missed reset or recurring dialog
falls back to the cold start loop.

The SP3 RDC cold start loop logs and retries a QMP guest-reset before a
power-off request if the recognised logon DLL dialog appeared or the
boot has emitted no E0 line, with up to 16 starts each for setup, b1 and
b2. A reset during the rig's requested power-off after E0 SETUP OK
completes setup. On the SP3 RDC profile with `acpi=off`, b1 can advance
to b2 after a guest-originated reset with a clean QMP monitor and QEMU
exit status 0. The camera must still be unplugged, attachment must not
have started, and the b1 serial log must contain `E0 EXIT install 0`
before `E0 POWEROFF` with no `E0 WANT plug` line. The saved check
re-reads that boot's log. A captured bugcheck, a reset after camera
attachment or an unsolicited shutdown stops the run and retains the
overlay.

Both 2000 modes stage the camera INF using `midiinst.exe`. Use
`--camera-inf` to select the NT camera INF. Once the controller has
started, the guest asks for quiet, plugs the camera and waits up to
seven minutes for the staged class match. `RDCUDEV.EXE show` records
the parent and interface devnodes for `046d:094c`. The simulated
high-speed UVC 1.1 profile has VideoControl and VideoStreaming interfaces
in the same association.

On XP, the guest stops at staging if it finds `usbvideo.inf`. The RTM
base also lacks Windows' EHCI driver, so the guest stages the RDC EHCI
INF before attaching the controller. On a base with `usbehci.sys`
and no `usbvideo.inf`, the guest waits for the inbox EHCI driver.
The disposable XP overlay uses the E0 System Properties setup to set
system-default driver-signing Ignore. Setup checks for System Settings
Change before opening Run and declines the restart if prompted. The RDC
path waits for both the PCI controller and the USB\RDCUEHCI_ROOT_HUB
devnode to start with problem code zero before quiet and the plug. The
serial log reports both instance IDs and their status. After the plug
it reports the composite parent, MI_00 camera function and rdcuvdu
start. The camera gets the same seven-minute start wait as on 2000.
Before /test, vidgd presses Finish on any open XP Found New Hardware
completion page and waits for the wizards to clear. The E0 watcher
continues to handle earlier pages. A wizard that stays open stops
capture with a serial diagnostic.

E0 brings back the text over COM1. A writable FAT16 exchange disk on the
last boot returns the raw `LIST.TXT`, `VIEW.TXT`, `BMP.TXT`, `JPG.TXT`,
`SNAP.BMP`, and any `SNAP.JPG`. The host samples the QEMU display between
the test launch and exit markers and keeps `screens/viewer-ui.png`.
On XP, the rig keeps one sample after a short settle. A slow launch
can leave the desktop or console in the PNG. The viewer-ui row reports
NOTREAD even when the PNG matches its recorded SHA-256 and both /test
markers are present. Inspect the PNG to see what was on screen.
The brief test window can elude sampling, and guest resolution and
small control labels affect English Windows OCR across hosts. The
Windows 98 SE, ME, XP and 2000 RDC setup paths still use host OCR.
`viewcheck.py` checks the WDM mapper at device index 0,
connection and preview, callback count, bitmap dimensions, luma spread,
snapshot reopening and the reference picture rows. Simulated readings
also require distinct snapshot luma levels and model trace evidence of
streaming and frames. The exchange row requires a verified returned
`LIST.TXT`. `result.json` records the model and Windows 2000 restore input
hashes as applicable.

The leg prints the viewer text, guest diagnostics, tails of the camera
and Setup logs (up to 80 lines per block), and each result row with its
reason to stdout. If the camera fails to start, the leg still runs the
viewer list and reference picture checks and skips the capture command.

```
python -B tests/guests/video/run_view.py selftest
python -B tests/guests/video/run_view.py host-preflight --system 2000 --camera uvcsim
    --base <disk> --pkg <folder> --e0cm <tool> --run <folder> --port <port>
    --qemu <qemu-system-i386> --windows <rdc-usb-windows> --model <script>
    --ehci-package <nt-ehci-folder> --camera-inf <nt-inf>
python -B tests/guests/video/run_view.py check <run folder>/<system>
```

The preflight arguments above form one command. Use `--cdrom` and
`--ks-source` on 98 SE and ME. `host-preflight` uses a temporary overlay
and exercises FAT16 read-back with `qemu-img`. The lane package exposes
the same check through `leg.ps1 <camera> <system> -CheckInputs`. For
Brio, preflight also checks the inherited usb-host buffer settings. Add
`inbox` after `2000` to check that mode. The build runs the viewer
self-test without booting a guest. `leg`
uses the same arguments under a guestq assignment and keeps `result.json`,
serial logs, screens and returned files. Exit 0 means the leg or check
passed, 1 means a check failed, and 4 means the host could not run the check.
