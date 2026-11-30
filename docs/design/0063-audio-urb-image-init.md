# 0063 - Initialize the audio driver's URB adapter before start

Status: proposed. Findings F4, F6 and F9, task 7.10.

## XP reading

In the single XP SP3/EHCI run final.realdev.wxp-x4-ehci-rec-r4, the
Sound Blaster X4 audio child advertised
USB\Vid_041e&Pid_3278&Rev_1070&MI_03 and USB\Vid_041e&Pid_3278&MI_03.
Its compatible IDs were USB\Class_01&SubClass_00&Prot_20,
USB\Class_01&SubClass_00 and USB\Class_01. The before-install snapshot
shows problem 1 and empty INF, match and service. SetupAPI's automatic
search favored signed wdma_usb.inf (USBAudio.NT, rank 0x2002) over the
staged oem0.inf (RDCUAUDXP.NT, rank 0xA000). The inbox driver also failed
to start. The rig's explicit install on MI_03 selected RDCUAUDXP.NT and
copied rdcuaud.sys under the Ignore signing policy (0xe000022f).
The next snapshots show oem0.inf, the 01/00/20 match, service rdcuaud
and problem 10. SetupAPI recorded CM_PROB_FAILED_START, and the guest
reported zero wave devices after the start wait.

## Driver correction

F4 had two causes. The first was missing URB adapter image registration.
Register the audio image with RdcuClAwImage at DriverEntry before
PcInitializeAdapterDriver, as the standalone MIDI front end does.
Without the registration, AwHold returns RDCUCL_E_PARAM inside
RdcuClAwBind, before any descriptor or selection request. RdcuClWhStart
returns that error and the audio glue maps it to STATUS_NO_SUCH_DEVICE.
The fix uses the adapter's existing image-hold path on x86 and amd64.

The second cause was the audio function wrapper's UAC2 IAD requirement.
XP's composite parent omits the IAD in the Sound Blaster X4's MI_03
configuration. The wrapper now uses the parser's collection discovery,
which starts at the first audio interface when the IAD is absent.
Keep the install path from record 0061 and the existing INF matches.

Build and check imports on both architectures, and inspect DriverEntry
in the linked images for the initialization call. Exercise the URB
adapter, audio front end and X4 descriptor handling on the host. Repeat
the XP recording leg with the rebuilt x86 image. The expected guest
result is MI_03 bound to rdcuaud at problem 0 and started=1, with an RDC
wave input and a completed capture. The XP r11 reading below meets these
conditions.

## Host verification

The staged r4 image matched its build copy by SHA-256 and its link map
omitted RdcuClAwImage. The rebuilt x86 and amd64 images both call it
before PcInitializeAdapterDriver and passed the build's import checks.
The URB host suite passed with all 241 altered copies caught. Its
TestNoImage case reproduces RDCUCL_E_PARAM with zero descriptor
requests before the driver object is supplied.
The audio core and planner checks exercised the X4 descriptors,
including the XP composite child's captured configuration. The audio
front end tests and audio rig selftest also passed.

## XP rerun and opt-in start trace

The XP x4-ehci-rec-r5 reading used the rebuilt x86 image. Its medium
and build copy share SHA-256 6e372e8f2b86add193e3ac13b5dad4637fc3c39dbdc6c176cc9c325cfbe3c6d7.
The r4 medium matches the previous package
(e8b95c2e3e5bcee3075260337deff0d2560081c89188057ae6e73a059ec6e219).
The INF is identical in both. On both runs XP first chose inbox
usbaudio, then the forced install selected RDCUAUDXP.NT from AUDPKG,
copied rdcuaud.sys and left rdcuaud on 041E:3278 MI_03. The compatible
match was USB\Class_01&SubClass_00&Prot_20. SetupAPI reported problem 10
after the forced install, and the guest found no wave devices. The b2
debug console was empty and the start NTSTATUS was unavailable.
Both USB captures have the same 118 records after removing packet
identifiers and timestamps. The wire does not show requests answered
by the composite child itself.

Use build-aufe.ps1 -LogE9 to build an x86 probe alongside the regular
amd64 output, using the start trace transport of record 0062. Keep
the INF matches and start behavior. Trace image initialization, add,
start dispatch and callback, host/URB bind, class match and attach,
audio format discovery and PortCls registration. Each status is
hexadecimal. Host traces report contract and USBD values as labeled,
and the audio front end reports NTSTATUS. The rig keeps the raw E9
files and includes the rdcuaud lines by boot in result.json.

Verify both build variants, their import checks, the audio and URB
host suites and the audio rig selftest. On XP rerun the X4 recording
leg with the x86 probe and look for the first failing call and its
status in debugcon-b2.log and result.json alongside the SetupAPI log.
A successful start should report problem 0, started=1 and an RDC wave
input.

The regular and probe builds passed their x86 and amd64 import checks.
The strings of the opt-in start trace were present only in the x86 probe.
The audio host and front-end checks passed, including the WINUSB reference
vectors.
The URB host suite passed and caught all 241 altered copies.
The rig selftest passed. A host check with a synthetic E9 line and the
r5 guest output verified that result.json records the line in b2 and
preserves the r5 verdict.

## XP r6 start trace

In final.realdev.wxp-x4-ehci-rec-r6, debugcon-b2.log recorded
`attach status interface fffffff9` followed by `audio prepare c000000e`.
The attach error came from the wrapper's IAD requirement after image
registration let start reach class attach. The XP r11 reading below
checks start with the collection-discovery fix.

## XP r9 wave enumeration and recording probe

In final.realdev.wxp-x4-ehci-rec-r9, debugcon-b2.log lines 32 to 44
show six render and two capture format entries, successful WaveCyclic
and topology port initialization and subdevice registration, both physical
connections, and a successful start callback. The guest reports started=1
at serial-b2.log line 82 and zero WinMM inputs and outputs at line 4803.
The USB capture shows successful UAC2 RANGE replies from source 33
(48, 96 and 192 kHz) and source 37 (48 and 96 kHz). Its SET_INTERFACE
requests all select alt zero and it contains no isochronous traffic.
The XP descriptor capture has render interfaces 4 (data 01, feedback 83)
and 6 (data 02, feedback 85), and capture interface 5 (data 81). The
captured-descriptor tests can select stereo 16-bit PCM at 48 kHz in either
direction.
The guest's `rec 5>COM1` consumes `5` as a redirection handle in CMD.
The record command consequently produces no recording result. The
zero-device result comes from a separate call to WinMM after driver start.
The XP base image has AudioSrv set to automatic, with neither SysAudio
nor WDMAud installed and no Drivers32 wave mapping at that point. The r9
SetupAPI log records the installation of the SysAudio and WDMAud software
devices. It does not show their state at the time of the WinMM call.

Separate the numeric guest command arguments from their redirects. On XP,
report and attempt to start Windows Audio, then give WinMM up to twelve
fresh enumerations with five seconds between attempts. Keep the existing
pass criteria and record the Drivers32 mappings and active KS render,
capture, topology and SysAudio virtual interfaces alongside the wave
counts. Extend the opt-in E9 trace with the parsed streaming alternates
and endpoints, UAC2 clock source and rate discovery, and the status of
the stream-start request. Emit one `alt if/set ep/fb term/tag ch/bits`
line for each alternate with a data endpoint. In each hexadecimal field,
the first value is in bits 15:8 and the second is in bits 7:0. The probe's
32 KiB host log ring has room for all 128 parsed alternates and both
directions' clock and rate lines, with up to 32 rates per direction, before
the executor drains it. The regular driver keeps its existing registration
and stream behavior.

Run the audio host checks, the rig selftest and the regular and E9 import
checks. The XP rerun should report active RDC filters, an operating Windows
Audio service, RDC wave devices in both directions, and a completed capture.
The r9 evidence leaves the cause of the zero WinMM counts open.

The build-host audio, core, front-end and function-table checks passed,
including the captured X4 descriptors and the WINUSB reference vectors.
The rig selftest passed and the guest helper built with MSVC 6.0 without
warnings. Both WDM variants passed the x86 and amd64 import checks. The
trace strings appear in the E9 x86 image: `descriptor`, one compact
`alt if/set ep/fb term/tag ch/bits` line for each data alternate, the UAC2
clock, `rates` and `rate` lines, and `stream start`, as `rdcuauwg.c` writes them.

## XP r10 interface installation (finding F4)

The X4 starts in two seconds. PortCls registers both filters and both
physical connections. The UAC2 clock queries return three render rates
and two capture rates. Render, capture and topology interfaces are active,
AudioSrv is running, and the Drivers32 wave, MIDI and mixer aliases point
to WDMAud. The sole virtual KS interface belongs to SysAudio, and all
twelve WinMM retries return zero wave devices.

SetupAPI records `DIF_INSTALLDEVICE` for the rig's Have Disk install
without a preceding `DIF_INSTALLINTERFACES`. The latter applies
`[RDCUAUDXP.NT.Interfaces]`, including the KS proxy CLSID and friendly
name on the two AUDIO interfaces. PortCls can still register and enable
interfaces at start even when the installer skipped this metadata. The XP
image's stock `wdma_usb.inf` installs interface metadata on its `GLOBAL`
interfaces and uses the system's WDMAudio registration. The RDC PortCls
INF uses `Wave` and `Topology`, matching the driver. Render and capture
categories continue to follow the miniport's actual pins (record 0043,
sections 12.4 and 12.9).

Apply the selected driver's interface section before installing the
device in `midiinst`. Check the audio INF's interface names, categories,
proxy entries and WDMAud registration on the host. Have the XP stack
probe report the two AUDIO interfaces and their metadata and enumerate
WDMAud itself. On the X4 rerun, verify that SetupAPI applied the interface
section, both AUDIO interfaces have their metadata, and WinMM exposes the
RDC devices and completes capture.

## XP r11 real X4 reading (finding F4)

F4 passes in final.realdev.wxp-x4-ehci-rec-r11, a single XP SP3 emulator
reading on EHCI with the real X4. SetupAPI records DIF_INSTALLINTERFACES
and applies RDCUAUDXP.NT.Interfaces (setupapi.txt lines 4578 to 4583).
MI_03 is bound to rdcuaud at problem 0 and started=1 (serial-b2.log
lines 73 and 115). Both RDC AUDIO interfaces have the KS proxy CLSID
and friendly name (lines 4872 and 4874). WinMM finds one RDC input and
one RDC output (line 4889), and capture completes with 960000 of 960000
bytes in 10266 ms (lines 4961 to 4963). The queue records exit 0.
Capture timing remains under F9.

## XP capture payload stalls (finding F6)

Emulator readings on Windows XP SP3's EHCI with the real X4 locate the
empty lengths at the host transfer callback. Guest polls usually consumed
successful, zero-length packet descriptors from the completed queue.
Payload stalled at both host buffer depths tested. The comparisons had
other emulator processes present and overlapping X4 attachments, so the
effect of depth remains open.

F6 also occurs on XP SP3 through the RDC xHCI stack. In the single
traced capture, the Windows host's libusb callbacks already returned
successful, empty descriptors for 15107 of the 15142 empty guest
polls. The other 35 polls found no completed descriptor. Every
nonempty callback byte reached the emulator's USB capture, and the
audio engine and ring counted those same 181008 bytes. The F6 payload
shortfall is present in the Windows host's USB completion results,
upstream of the emulator's packet delivery and the RDC drivers.

A continuously submitted host capture with a simultaneous physical USB
trace is owed to distinguish missed host service from empty X4 responses.
See the [F6 test record](../testing/x4-xp-capture.md#capture-payload-stalls-finding-f6).

## XP half-rate capture (finding F9)

Should the real X4 capture be repeated through xHCI on XP SP3 and
through the xHCI98 path on Windows 98 SE? (maintainers: "try again").
Use RDC USB Windows and RDC Audio on XP SP3. Use xHCI98 and the
usb-wdm-free UAC 2.0 control on 98 SE, as in xHCI98's recording trials.
The capture rig verifies the selected controller driver before plugging
the X4 and checks the audio driver and WinMM capture. Keep the USB host
trace and packet capture for a shortfall. F9's EHCI retirement probe has
no iTDs to read on xHCI. The existing EHCI readings stand.

The first XP xHCI attempt reached the controller but XP blocked the
unsigned root hub's automatic install. Before attaching the X4, the
rig checks that the root hub is started on rdcuxhci and uses Have Disk
from the staged controller INF if the hub needs binding. After the
plug it checks and, if needed, installs the X4's RDC composite parent
the same way before the audio function install. The host checks
require both started devnodes in the serial log. The XP repeat reached
capture and showed the empty-packet symptom of F6. The 98 SE install
stopped before its wave probe and restart. The
[xHCI test record](../testing/x4-xp-capture.md#the-xhci-capture-repeats)
gives the evidence for both readings.

The next attempts reached audio driver start on both systems. XP
published the RDC capture and render interfaces, and WinMM reported
no wave devices. On 98 SE the setup dialogs settled and the rig asked
for a restart, but the install boot did not exit on that request.
The scratch wrapper `x4t-launch.py` checks that the X4 is detached
before requesting a guest restart and reattaches it on the next boot.
On XP it retries the boot once if the wave wait expires and reuses
the installed audio binding. On 98 SE it requests a restart after
setup settles and probes WinMM on the next boot. The wrapper rejects
a restart that times out.

Question 1347 records the audio rig's boot limit. The fourth boot
lets the XP RDC xHCI leg retry after detaching the device. The host
self-test checks the constructor's limit of four with a host stack
or on Windows 98 SE, and three otherwise.

The traced XP repeat restarted, bound the RDC xHCI and audio drivers,
and recorded through WinMM. It bypassed the EHCI retirement path of
F9 and preserved every payload byte returned by the host callbacks
through the audio engine and ring. F6 still limited WinMM to 180480
of 960000 bytes in 50063 ms. In the 98 SE attempt with `x4t-launch.py`,
the `wait9x` helper returned an argument error when asked to wait 420
seconds, above its 300-second limit. The batch took its setup-dialog
exit before any restart request or WinMM call. The scratch wrapper
`x4u-launch.py` retries the 300-second wait once on timeout.

The 98 SE repeat is complete (maintainers: "the 98 SE capture over
xhci98 is no longer owed"). The `x4p/x4y` scratch rig confirmed detach
before requesting a restart through the serial helper, and the guest
acknowledged it. After reattach on the next boot, WinMM returned all
960000 requested bytes with usb-wdm-free's UAC 2.0 driver over xHCI98.
The F6 capture shortfall was not seen in this single emulator reading.
See the [completed 98 SE capture](../testing/x4-xp-capture.md#windows-98-se-completed-capture).

Question 1335 records the answer (maintainers: "Fix these confirmed faults").
Emulator readings on Windows XP SP3's EHCI with the real X4 show two
payloads per frame at the emulator boundary and alternating zero lengths
in successful URBs returned by XP, before adapter packet mapping. The
engine and ring preserve the bytes delivered to them. QEMU's EHCI timing
correction fixes early slot service and IOC, and the alternating loss
persists with that correction.

For the retirement reading, the maintainers' answer under question 1335
limits the account to the observed loads (maintainers: "say only what
the reading shows"). In the slot-1 confirmation on the corrected timing
build, XP read slots 0 and 1 at PC 0xf7affb61. The trace shows no slot-4
read at the retirement PCs for the observed capture iTDs. The twelve
iTDs matched to three returned URBs each held completed 92-byte results
in slots 0 and 4. The slot-1 load returned zero while the snapshot of
the same iTD still showed the completed slot-4 word. Each URB returned
lengths [92, 0, 92, 0, 92, 0, 92, 0] with zero errors before adapter
mapping.

F9 is in XP SP3's `usbehci.sys` retirement, outside this product. A
sustained capture of 960000 bytes in about 5 s remains owed under task
7.2-R. See the
[F9 test record](../testing/x4-xp-capture.md#half-rate-capture-finding-f9).

**The ring is not the cause.** The capture path writes each packet's whole
frames into the stream's ring (`WgData`, `RdcuAuFeData`,
`RdcuAuFeRingWrite`), whose write cursor is the position PortCls reads
(`GetPosition`), with a notification each `SetNotificationFreq` spacing of
bytes written. `tests/host/rdcuautf.c` (`TestCaptureReader`) now runs the
X4's stream through it for 10 s, eight 96-byte packets a transfer, against
a reader built as WaveCyclic reads: at each notification it asks the
position and copies from its own offset up to it across the wrap, with and
without a cap of one notification frame a service, at the ring's own size
and after `SetBufferSize` of 15360 and of 12000 bytes. In every case all
1920000 bytes reach the reader, in order, once, with a notification every
1920 bytes. No byte or frame unit is mixed in the path either: the PCM
alternate is written as it is (`RdcuAuFeStartOf`, the wire and ring frames
both 4 bytes).

**The trace.** `LastFrame` is the start frame of the most recent data
completion, or unknown if that completion failed or the layer below did
not supply a frame. `FrameStep` is the distance between two adjacent
successful completions with known frames, or zero when either is missing.
`Delivered` counts capture packets passed to the data callback with
nonzero bytes. `tests/host/rdcuautp.c` reads the counts across both kinds
of break in the frame sequence.

The x86 start probe (`build-aufe.ps1 -LogE9`) starts a fresh ring trace
with each capture start, alongside the engine's counts. The last
notification setting carries into the run. Trace lines are written to
port 0xE9 at the first counted transfer back, every 250 more, and at the
stream's halt. Line values marked high and low are the two 32-bit words
of a 64-bit byte total.

| Line | Values |
|---|---|
| `capture xfers failed ms used` | counted transfers back, failed packets, ms since the first (interrupt time), the ring's buffer size |
| `capture packets minlen maxlen` | packets that wrote bytes to the ring, the shortest and longest writes after conversion |
| `capture ring bytes high low` | bytes written to the ring after conversion, high and low |
| `capture per xfer min max notifies cap` | packets that wrote to the ring in one transfer, least and most; notifications given PortCls; the ring's capacity |
| `capture position calls max last lap reads` | `GetPosition` calls, the largest and last offsets read, and reads after at least one ring's worth of writes since the baseline |
| `capture position advance high low` | bytes advanced through the position reads, high and low |
| `capture copies refused end` | `CopyFrom` calls, those refused, and the furthest end successfully copied |
| `capture copy requested high low copied high low` | requested bytes and successfully copied bytes, each high and low |
| `capture size calls asked freq bytes` | `SetBufferSize` calls and the last size asked during the run, the notification spacing in ms and bytes |
| `capture engine xfers bytes errors packets` | at the halt: the engine's transfers, bytes delivered (low 32 bits), packet errors, packets a transfer |
| `capture engine span frame step delivered` | at the halt: a transfer's span in microseconds, `LastFrame`, `FrameStep`, `Delivered` |

The position advance uses bytes actually written since the previous
position read, or since the start, STOP or last change to the ring's
used size if more recent. A full lap can advance the writer without
changing the returned offset. Writes between a position read and a
resize or STOP are left out of the advance. The test in
`tests/host/rdcuautf.c` checks the ring capacity against its backing
array and reads a known byte sequence with delayed services and capped
catch-up reads. Every capped case must leave data pending at least once
and all cases must receive every byte through the scheduled services.

The trace's code and strings are in the probe alone. The regular image's
only changes to behaviour are the three engine counts.

A halt that does not reach the stream's stop (a closed gate) writes no
halt lines.

### The URB probe

The start probe reads the first four successful, nonempty eight-packet
isochronous IN URBs per pipe before `AwFinish` maps the packets. Its
`iso in frame packets bytes errors` line holds the returned start
frame, packet count, transfer buffer length and error count. Each
`iso in index offset bytes status` line holds an index and the offset,
length and status from that URB's descriptor. The function's completion
DPC owns the sample count. It records only descriptor fields, without
holding the adapter's device spin lock. The release image takes the
same path as before.
