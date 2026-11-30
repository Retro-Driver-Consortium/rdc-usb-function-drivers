# 0066 - Install the inbox WDM audio stack on Windows 98 SE and ME

**Status:** agreed under the blanket decision. Roadmap tasks 7.10 and 7.12-R. Amends record 0043,
sections 12.7 and 12.9, and the installation shared with record 0050, section 10.

The Windows 98 SE X4 repeat in the [test record](../testing/x4-passthrough.md)
found the RDC Wave and Topology interfaces with their metadata after a
cold restart. PortCls returned success for both subdevices and both
physical connections. The user-mode WDMAud mapping existed, but the
WDMAud kernel service and KSProxy were absent. Starting the device and
waiting another boot left WinMM with zero endpoints.

On Windows 98 SE, the inbox WDMA_USB.INF [USBAudio] install needs
KS.Registration and WDMAUDIO.Registration. The former copies and
registers KSProxy. The latter queues WDM_SYSAUDIO from WDMAUDIO.INF.
That command registers a SWENUM interface. The separate [WDM_SYSAUDIO]
device install copies the audio files, installs the WDMAud service and
queues KMixer and the software synths. An active SWENUM interface alone
does not establish that its device installation finished.

Use the same inbox sections through AlsoInstall in the 98 SE and ME
[RDCUAUD] install, in both the class and manufacturer INFs. The Windows
XP DDK OEM sample src/wdm/audio/ac97/driver/ac97smpl.inf, [AC97SMPL],
uses AlsoInstall for this purpose so that Setup resolves the system
files from the Windows installation source. Windows can install KS
during the hardware wizard and queue SysAudio through its own INF.
Remove the RDC copy of the RunOnce command. Keep the NTKERN and
MMDEVLDR loader, audio mappings, settings and KS interfaces. The NT
sections keep their current dependencies and restart rules. Windows
supplies its files from its installation source. The RDC package
contains no Windows framework files.

Check both 9x dependencies in check-midinf.py and exercise its altered
copies. Offer the mounted CD beside the base CAB folder when the 98 SE
rig is asked for Windows files. Keep the restart and endpoint gates. A 98 SE guest reading must show the proxy
file and registration, WDMAud service, and both RDC wave directions
before capture or playback. ME still needs an install reading.

Reading ks.inf and wdmaudio.inf from the ME OEM CD's
WIN9X/PRECOPY1.CAB found [KS.Registration] in ks.inf and
[WDMAUDIO.Registration] in wdmaudio.inf. The latter queues WDM_SYSAUDIO.
An install on ME still needs a reading.

Apply the same 9x setup to the lone MIDIStreaming interface
(rdcumidi.inf, [RDCUMIDI], amending record 0020, section 7.5). It uses
the same WDMAud and KSProxy path, so its old SysAudio-only RunOnce
entry has the same dependency gap. Keep the MIDI mappings, loader
and interfaces. Check that the bare 9x sections of both drivers use
AlsoInstall with both inbox sections and carry no Include or Needs.
The NT MIDI installs retain their existing dependencies.

Apply the same inbox registration to the Windows 98 SE UAC1 test
package (record 0015, section 5.4). Its loader and PortCls registration
can start the device without publishing a WinMM endpoint when the
first install leaves out KS and WDM audio registration. Use AlsoInstall
for both sections, and let WDMAUDIO.INF queue SysAudio. The test driver's
binding, settings and wave interfaces keep their existing definitions.
Check both dependencies and the absence of the old RunOnce entry on
the host. In the OHCI playback reading, require 48 kHz stereo open,
completed close and at least thirty 100 ms windows of the 1 kHz tone.

## Publish the topology before the wave filter

Start registers Topology before Wave on Windows 98 SE, ME, and Windows
2000 and later. Both ports are initialized before publication, and both
physical connections are registered after the subdevices. The UAC1 test
driver mirrors the registration order. The inbox installation and the
Wave and Topology reference strings keep their existing definitions.

If Wave registration fails after Topology was published, try to
unregister Topology before releasing the local port references. If
either physical connection fails after both subdevices were published,
try to unregister Wave and then Topology. Query each port for
IUnregisterSubdevice and release every interface acquired. This adds
no PortCls import. Where the interface is unavailable, including on
Windows 98 SE, ME and 2000, the registration remains with PortCls for
removal. Return the original start error even if withdrawal fails.
If capture connection registration fails after render succeeded, first
query Wave for IUnregisterPhysicalConnection and both ports for
IUnregisterSubdevice. Withdraw the render connection before Wave and
Topology. If any interface is unavailable or the render withdrawal
fails, leave the registrations for PortCls to remove. Release every
interface acquired and return the original capture error.
[PortCls unregister interface availability](https://learn.microsoft.com/en-us/windows-hardware/drivers/audio/dynamic-audio-subdevices)

The [pre-fix X4 r2 emulator reading](../testing/x4-passthrough.md#windows-98-se-ehci-with-alsoinstall)
on Windows 98 SE found active RDC render and capture KS interfaces
after cold replug and zero WinMM endpoints. The single
[X4 fix1 emulator reading](../testing/x4-passthrough.md#windows-98-se-ich9-ehci-topology-first-reading-fix1)
with topology-first found both WinMM devices after restart and completed
playback. The earlier [UAC1 xHCI reading](../testing/uac1-test-driver-w98se.md)
worked with Wave registered first. The X4 result leaves timing and the
effect of the order unresolved.

Capture opened and started in fix1, then timed out short of its byte
target. The missing payload was already visible at QEMU's usb-host
isochronous IN boundary. The capture shortfall is a rig limit, with the
exact source of the empty completions still unresolved. The native X4
control was queued and its result had yet to be read.

The [audio front-end host suite](../testing/audio-front-end.md#portcls-registration-order)
uses a fake PortCls call boundary to check publication and link order,
failures and optional connection and subdevice rollback. The E9 probe remains a
diagnostic for pin offers, intersections and stream opens.
