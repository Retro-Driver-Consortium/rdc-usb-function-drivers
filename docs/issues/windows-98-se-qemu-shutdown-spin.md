# Windows 98 SE shutdown spin under QEMU with TCG

**State.** Open as an environment issue of the Windows 98 SE base under
QEMU with TCG. The trigger and the 16-bit module remain unidentified.
The maintainers accepted the viewer's functional readings for release 1
and deferred diagnosis to [release 2 task 8.8](../roadmap-release-2.md#phase-8---video).
See the [release 1 decision](../roadmap.md#windows-98-se-shutdown-spin-release-1-acceptance).

**Environment.** The viewer and controls used `w98se-nonusb.qcow2`
(SHA-256 `4fe54dfbb5df04cf8f3968e4a68a8279a503840b9df7f5c424ef1513d6e1c3c9`),
TCG and the base's APM power-off path. The staged `qemu8k` build is QEMU
11.1.2 x86_64 for Windows, built from
`4fc49f46dc95d4a27de2509e7fceb2931e91faeb` with the 8 KiB USB endpoint
zero buffer change and vvfat enabled. The staged executable's SHA-256
is `873f280f458f860683b5f0d1854b866f67c454130d1ab477cbd4f9327f3b13d7`.
This hash identifies the staged rebuild. Earlier legs have no per-run
executable hash. The staged firmware includes SeaBIOS `bios-256k.bin` (SHA-256
`ae6f6aa973aaccc143f57aa960fb035fd9de4daee4ad0cd713322f8c259e7650`)
and `vgabios-stdvga.bin` (SHA-256
`e8fc9e55790dbe3cb31f019a3deb57206ba6c54f5e581adb2ab2677a9d391472`).
All Windows 98 SE viewer legs and shutdown controls used the rig's
`98se` profile (`-machine pc -cpu pentium3 -m 256`, with ACPI on).
The staged `tests/guests/run_e0.py` defines the profile at lines 51-52.
In the G29 evidence, `G29-work/shutdown-control.py` (lines 240-248)
selects `98se`, and `G29-work/staged/run_view.py` (lines 384-385)
changes only the host power-off setting for Windows 98 SE. The saved
launches in `G29-work/rem1/cmdline-b3.txt` and
`G29-work/viewer-big8k-98se-k1-r2/cmdline-b3.txt` show the same options,
with EHCI added after setup. In the viewer rig, `acpi=off` applies only
to the Windows 2000 SP3 profile (`run_e0.py`, line 56, and staged
`run_view.py`, lines 29 and 392). The installer rig's
`wng2b-98se-combined` used stock QEMU with TCG, the same base and plain
`-machine pc` (`G29-CONCLUSION.txt`, lines 37-40).

**What was observed.** Four of seven completed viewer legs spun after
requesting power-off. Two of six short control runs spun without RDC
drivers or EHCI, and one of six spun with RDC drivers and no camera.
Two matched-uptime runs without RDC drivers or EHCI powered off cleanly
after 300 seconds idle in b3. The [viewer test record](../testing/viewer.md#known-environment-issue)
names the counted spins and distinguishes viewer legs from control runs.

Viewer samples included ring-0 VTD at `C005335E` reading the PIT counter,
VPICD at `C00514A1` updating the IRQ0 mask, and VMM at `C000CB24` and
`C0003698`. Ring-3 samples landed in 16-bit protected-mode Windows code
at selector `014F`. Both short no-RDC spins sampled `C00514A1` and VMM
`C000A933`. The RDC control without a camera sampled VMM at `C00036D0`,
`C000A700` and `C000370E`. All sampled code was Windows code.

The installer rig's `wng2b-98se-combined` b2 boot used RDC xHCI with a
working USB stick and a USB serial device that enumerated without a
function driver. With no camera or viewer, it showed "Windows is
shutting down" and was still running 423 seconds after the power-off
marker. Ring-0 samples included VMM `C000A933`, also seen in both no-RDC
spins, and `C000A881`, also seen in `viewer-g29-no-rdc-8` and
`viewer-ctl-big2453-98se-rem2`. The matching samples support the same
class of hang with plain `pc` in both rigs. The immediate cause is
still open.

**What follows.** Diagnose the trigger after the release 1 cut and
identify the 16-bit module from a captured spin. Record the results of
comparisons across QEMU builds, accelerators and Windows 98 SE power
configurations in release 2 task 8.8.
