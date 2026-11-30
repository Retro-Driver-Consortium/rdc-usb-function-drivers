# 0065 - Complete audio installation in the Windows 98 SE X4 rig

**Status:** agreed under the blanket decision. Roadmap tasks 7.10 and 7.12-R.

The Windows 98 SE X4 leg starts on a base without an installed WDM audio
device. Its first post-install probe is triggered by the rdcuaud device
node starting. This is sufficient to test the driver's start callback but
does not establish that Windows has installed its software audio devices
or published WinMM endpoints. The 98 SE CD's wdmaudio.inf gives the
native SysAudio installation command and the files and registrations it
applies. The product INF already requests that step during hardware
installation.

A control on the same base, with no audio hardware, consumed the
SysAudio RunOnce command and created an inactive SWENUM interface.
WDMAud and KSProxy registration were still absent. Let the native audio
wizard install the X4 and run the product INF's setup. Read the system
audio files and registration before and after the plug, and read the
X4's PnP data and KS interfaces with their proxy metadata. Wait a bounded
time for WinMM after driver start. If the X4 has started and either
RDC wave direction is missing, request one normal Windows restart and
continue on a new QEMU process with the same overlay. A warm restart
inside one QEMU process stalled at the Windows 98 logo in the no-device
control. The X4 is attached once per process, with a full Windows
shutdown between attachments and before any streaming. The final boot
reports registration and waits for WinMM again. Record and play only
after WinMM reports both RDC directions. The XP leg uses its existing
manual install and service wait.

The restart uses the same shell entry point as the E0 rig's Windows 98
SE shutdown, with the reboot flag. The batch starts it asynchronously
and exits. A console process calling ExitWindowsEx during a control
reading blocked the 98 SE shutdown with an End Task dialog. The host
ends the run if the install boot has not shut down after five minutes.

The host self-test checks the phase order, the restart guard, the cold
boot's attachment and the unchanged XP leg. A guest reading must show whether
system setup completed, whether the native wizard published the X4
interfaces, and whether WinMM has both directions.
The record of the f10 guest and subsequent readings is
[the X4 passthrough test record](../testing/x4-passthrough.md).

## Let native Plug and Play finish before restarting

The hardware wizard for the X4's unbound modem was still open when the
rig requested the restart. The restarted guest attached the X4 while
the WDMAud service was still missing, and opened the modem wizard
again. The emulated playback control, which had no auxiliary function
to install, had a WDMAud ImagePath and a started KMixer before its
cold-boot plug. These readings show that the restart overlapped Plug
and Play. They leave the exact result of the SysAudio RunOnce command
open. See the line references in the X4 test record.

On 98 SE wait for a quiet interval with no Add New Hardware Wizard,
New Hardware Found or Insert Disk window. Give the watcher time to
finish walking the dialogs. If they remain open at the deadline, log
it and end the reading. On the restart path invoke the same normal
shell restart after the poller console has closed. On the cold boot,
log the inbox audio state and give Windows a bounded wait for WDMAud's
service registration. If it is still missing, log the timeout. Wait
for the same quiet interval before attaching the X4.
Report the SW software device devnodes and KMixer RunOnce values to
show how far their setup got. The rig lets Windows own this setup and
keeps the existing two-direction WinMM gate. The XP leg keeps its
existing sequence. Check the 98 SE wait, exit and restart ordering and
the XP leg in the rig self-test.

## Complete the X4 wizard before the wave probes

The EHCI reading with rdcuaud started left the audio wizard on its
successful Finish page. Its older guest executable printed usage for
the new stack and wait commands. The 98 SE leg checks the guest
executable's setup capability before staging. During the bounded
post-plug wait, it can cancel the explicitly named X4 HID and modem
setup pages and press Finish on the successful RDC audio page. Once
rdcuaud is started, it can also handle a success or native no-driver
page that omits the device name.
The screen watcher still walks the normal selection and file-copy
pages. Use the wizard's own enabled controls, including when the poller
has focus. Give pending dialogs time to clear before probing or
restarting. If a dialog remains, record its title and fail the setup
check. Host tests cover the batch gates, the result, and the wizard
controls. A repeat with the X4 is needed to verify native dialog
handling on Windows 98 SE.

Record 0061 and the sbx4 configuration identify interface 0 as HID,
interfaces 1-2 as CDC and interfaces 3-6 as UAC2. Record 0036 assigns
native HID to the system on Windows 98 and later. The audio rig can
leave an auxiliary function unbound while testing MI_03. The product
binding follows those records, including use of the inbox HID driver
where Windows can bind it.
