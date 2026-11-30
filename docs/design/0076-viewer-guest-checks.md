# 0076 - Camera viewer guest checks

Status: Proposed. An independent review checked the record. It was
written with its code and stays Proposed until the maintainers take it.
This record covers the viewer rig for roadmap task 8.6-R.

## 1. Preview screenshot

Keep a sampled display from between the guest's /test launch and exit
markers when one is available. Record its digest and report the validity
of the saved artifact as NOTREAD for viewer-ui. The screenshot can be
inspected by a reader. English Windows OCR depends on the host language
pack and can miss the title and small control text at guest display
settings. The guest log and bitmap still decide the functional checks.
Keep OCR in the setup paths that already use it.

## 2. XP RTM camera installation

Let the disposable XP overlay use the E0 System Properties setup for
system-default driver-signing Ignore. Both the PCI controller and RDC
root hub use the rdcuehci service. On XP's RDC path, poll for a started,
problem-free PCI devnode running that service and then do the same for
the USB\RDCUEHCI_ROOT_HUB devnode before requesting quiet and plugging in
the camera. Log the matching instance IDs and status, followed after
the plug by the existing parent, interface and camera driver receipts.
On XP with inbox EHCI, continue to wait for usbehci. Keep the other
systems' controller checks and the product drivers and INFs as they are.

After the camera starts and before /test, the XP guest helper closes any
visible Found New Hardware completion page by pressing Finish. Allow the
setup watcher to walk earlier pages while the helper waits. Require a
short interval clear of those wizards before launch and stop capture
with a diagnostic if a wizard stays open. Give the viewer a short settle
before taking one display sample on XP. A slow launch can leave the
desktop or console in that sample. The viewer-ui row stays NOTREAD
even when the /test markers are ordered and the digest matches.

## 3. Checks

Exercise the generated XP batch fail branches, instance matching, and
the saved verdicts on the host. Cover absent, invalid and intact preview
artifacts and ensure each leaves the functional result to the existing
checks. Check the wizard step's order, timeout path and sample timing on
the host. In the next XP emulator reading, first inspect the saved PNG
for the viewer in front and check that the camera wizard closed before
/test. The pre-plug PCI and root hub receipts and post-plug RDC composite
parent, MI_00 function and started rdcuvdu receipts also remain required.

## 4. Physical Brio 100 through QEMU

Use the passing NT 4.0 AVStream Brio leg's usb-host settings, `isobufs=16`
and `isobsize=128`, in the shared Brio attach code. Log the settings when
issuing the QMP device add. Check the QMP arguments and host log in the
native rig self-test and the inherited settings in viewer host preflight.
The build's viewer self-test also checks the inherited QMP arguments
with a stand-in for the Windows guest harness.

The Windows 2000 SP4 inbox EHCI viewer reading (D6,
`viewer-brio-2000inbox-r3`, `usbhost-b2.pcap`) started rdcuvdu and preview
at 640x480 RGB24 from YUY2. PROBE/COMMIT selected 640x480 YUY2 and the
guest selected alternate 11 (3 x 1,020 bytes per 125 us microframe).
Endpoint 0x81 returned 23 of 23 empty successful IN completions in a
1.806 ms burst, followed by no further ISO traffic in the trace. The
viewer timed out with zero frames. The [Sound Blaster X4 capture rig
limit](../testing/x4-passthrough.md#capture-rig-limit) records 97347 empty
of 100020 successful IN completions on 98 SE EHCI. The capture probe
received 259240 of 960000 requested bytes in 50002 ms.
These readings establish a frame-delivery limit at the QEMU usb-host
isochronous IN boundary. The cause of the Brio polling stop is unknown.

The passing AVStream leg (`avs-brio-nt40-6`, `usb-host.json`,
`usb-trace.log`, `CAPTURE.TXT`) captured changing 160x120 YUY2 frames on
alternate 11 and had 8,708 empty of 34,955 IN completions. Use the native
KS rig's `--size 160x120 --fourcc YUY2` for an explicit format request.
RDCUCAM `/test` uses the format supplied on connection. Its command line
has no format selector, and the driver has no rig setting to reorder
formats. A scripted viewer format request would need a viewer change.
A streaming viewer reading with the physical Brio on real hardware is
still owed. The [viewer test record](../testing/viewer.md#physical-brio-100-through-qemu)
identifies the evidence for both readings.

## 5. Windows 2000 and XP crash evidence

The viewer's Windows 2000 and XP setup writes and reads back CrashControl
before it acknowledges setup. Disable automatic reboot and select the
small memory dump in the guest's system root Minidump directory. The
setup receipt records the expanded system root on COM1. The settings
are on the run's overlay. A boot-volume page file is needed for the dump.

Use a separate QMP connection for shutdown events and crash screenshots.
Record monitor readiness, the shutdown reason and process exit status
for each NT boot. An absent shutdown receipt fails the reading. A host
quit during requested power-off requires the guest's safe-to-power-off
screen captured during the shutdown wait. The viewer reads the screenshot
taken through the guest harness's capture hook. Recognise a STOP code or
characteristic Windows bugcheck text on a blue display. Retain unreadable
blue screens separately. After the attach request, two identical
graphics-mode blue text samples with
unreadable text count as a suspected crash and fail the reading. Allow
time for the guest dump before the monitor ends a detected crash.
Keep the system disk and its backing chain available after a crash or
unexpected exit. Record the retained path and fail the reading. A reset
or missing shutdown event by itself does not establish a bugcheck.

Check the setup script and QMP monitor on the host with simulated events
and screens, including missing shutdown screenshots and each accepted
shutdown reason. Preflight both Windows 2000 paths and the XP RTM rig with
the large simulated configuration. The guest reading is still owed.


## 6. Simulated camera with a large configuration

For the large-descriptor readings, use `camsim_big.py`, which loads the
frozen usb-wdm-free candidate simulator. The scratch simulator added
configuration padding and a UAC 1.0 function, including its alternate
selection and empty isochronous stream. The scratch launcher also
offered a single-format YUY2 profile for the viewer. Keep those fixture
extensions beside the rig and use the candidate for the UVC behavior
and usb-redir transport.

`--config-total` sets wTotalLength using whole vendor descriptors at both
USB speeds. With `--audio-stub`, the trailing IAD associates AudioControl
interface 2 with AudioStreaming interface 3. Alternate 0 consumes no
bandwidth. Alternate 1 advertises mono 16-bit, 16 kHz PCM on endpoint
0x82 and returns empty successful packets. The endpoint advertises no
optional controls (Audio Class 1.0 section 4.6.1.2). The Type I format's
single discrete rate supplies the sampling frequency. Put the padding
before the audio IAD so a read ending at 2,048 bytes misses the second
association.
The 2,453-byte and 8,192-byte legs use this layout. The 8,192-byte leg
requires a QEMU build with an endpoint-zero buffer of at least that size.

Check descriptor walks, both speed variants, audio alternate and stream
handling, and the complete usb-redir descriptor reply on the host. Use
the same model arguments in host preflight and in the leg. Validate the
requested configuration before starting QEMU. Require a
successful full-length configuration transfer in the leg's usb-redir
trace. Log the SHA-256 of the wrapper and candidate before the leg boots
and retain those hashes in the result.

## 7. Windows 2000 SP3 logon recovery

The local viewer exhausted its cold starts on the base's `msgina.dll`
dialog. The home viewer saw the dialog before succeeding with the same
guest profile. The Windows repository's `ehci-base-images.md` records
more failures with concurrent guests and gives mixed results for fixed
RTC dates. Its `rdcuehci-hand-back.md` records logon after a warm Restart
on the same base. The failure's underlying cause is still open.

Enable one warm Restart per QEMU start for the local SP3 RDC viewer
legs. On the recognised dialog, use QMP `set-action` to let the guest's
Restart reset the running machine and wait for its guest-reset event.
Restore the normal reboot action before resuming logon handling. Give the
restarted guest the same quiet boot interval and save its logon screen
under a distinct name. A repeated dialog or missed reset uses the cold
retry budget. The home viewer, SP4 inbox path, hardware profile and
base image keep their existing settings.

Use host tests for the reset event, successful logon after Restart and
fallback when the event is missing or the dialog returns. Preflight the
local SP3 RDC camera legs. The next local guest reading must confirm that
this recovery reaches setup and the poller after a warm Restart.

### Cold starts and crash evidence

During SP3 RDC setup and the b1 and b2 startup waits, count a zero-exit
QMP guest-reset as a retry only before a power-off request, when it
follows the recognised logon DLL dialog or the boot has emitted no E0
line. Log the cause and use the existing limit of 16 starts per phase.
For setup, accept a guest-reset after E0 SETUP OK and the rig's explicit
power-off request as a completed setup. The archived large-configuration run reached that sequence and
was stopped by the crash check before b1.

On the Windows 2000 SP3 RDC profile with acpi=off, b1 can also end with
a guest-originated reset after the power-off helper runs. Accept that
exit only when the same boot's serial log records successful INF staging
(E0 EXIT install 0) followed by E0 POWEROFF, with a clean QMP monitor
and zero process exit status. Require that camera attachment has not
begun, the camera is unplugged and the serial log contains no E0 WANT
plug line. The saved verdict checks the same serial log and camera state.
Use host fixtures for the accepted exit, missing, late or failed staging
receipts, camera plug requests and resets during and after attachment.
Exercise the profile, boot tag, shutdown origin, process status and
monitor guards in both live and saved checks.

A captured or suspected bugcheck takes precedence over recovery. From
the camera attach request onward, a reset or unsolicited shutdown stops
the reading and retains the overlay. During logon, only the single
guest RESET expected for the requested warm Restart may continue in
the same QEMU process. Check both cold retry causes, the setup power-off,
post-attach exits, missing monitor receipts, navy text screens, bugchecks,
the cold-start limit and the final verdicts with host fixtures.

## 8. Prompt Windows 9x power-off

Require a separate QMP shutdown receipt for setup and every poller boot
on Windows 95, 98 SE and ME. Read the poller's E0 POWEROFF marker on the
monitor connection's polling cadence, independently of the dialog loop.
For setup, timestamp the host shutdown command when it is sent. Require
QMP SHUTDOWN with guest=true and reason=guest-shutdown, followed by a
natural QEMU exit with code zero, within 30 seconds of the request.

Decide the boot verdict before host cleanup. A timeout, reset, host quit,
missing event or failed monitor stops the leg. Keep the overlay, serial
logs, event evidence and screens. Check the same receipts when reading
saved results, including coverage of every required boot. Keep the NT
shutdown rules and exceptions in sections 5 and 7.

If QEMU is still running at 60 seconds after the power-off request, pause
it over QMP and take one CPU 0 capture before cleanup. Save the register
text with GDTR, cached LDTR and CR3, the GDT and loaded LDT by their
inclusive limits, 4 KiB each around CS:EIP and SS:SP or SS:ESP, the low
16 MiB of physical memory, and a screen. Put the files in the run folder
with one boot tag and UTC timestamp. Use the SS D/B bit to choose the
stack pointer width. Keep the earlier failure screen. A failed pause
allows a best-effort capture. Skip an LDT dump when LDTR is null. Log
skips and save outcomes as they occur. Give the collector at most 27
seconds before returning to cleanup. At the deadline log the timeout
while any in-flight operation can still report its outcome if it returns
before the process exits. The receipt determines guest-exit
independently of the capture.

Use `resolve_sel.py` offline to associate a selector with a loaded Win16
NE module and segment. Translate linear addresses through the captured
non-PAE page tables, find NE blocks through the descriptor tables, and
follow the KERNEL module links where readable. Report aliases, unlinked
candidates and ambiguity. The resolver accepts an omitted LDT file for
a null LDTR. The loaded NE layout comes from chapter 7 of Matt Pietrek's
*Windows 95 System Programming Secrets*. Verify the module link and
loaded segment records against the first real Windows 98 SE capture
before relying on the reported ownership.

Use host fixtures for prompt and late exit, reset, host quit, missing and
malformed evidence, and monitor failures. Check that a failed boot cannot
start the next one and that cleanup cannot supply a passing exit code.

Use fake QMP to check the +60 s trigger, both stack pointer widths,
null LDTR, prompt exit, capture outcomes and the time budget. Use
synthetic descriptor tables, page tables and loaded NE blocks to
check selector validation, competing owners and ambiguity in the
same host-only self-test.
