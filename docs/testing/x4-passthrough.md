# The Creative Sound Blaster X4 by passthrough: a first session

This is the first session with the fourth device of record 0017, section 5.1 ("Real devices, in order of use"). The device is the Creative Sound Blaster X4, `041E:3278`, USB Audio 2.0 at high speed. QEMU's `usb-host` passed it to Windows 98 SE under rdc-usb-windows's xHCI test driver, with usb-wdm-free's `uac2` as the audio driver. The session did three things. It read the descriptors on the build host. It enumerated the device in the guest. It made one 3 s play and then one 3 s capture. No libusb line came other than the one the stop rule ignores, and the host's System log held no USB warning or error. QEMU dropped most of the play's packets for want of free buffers. Both streams took many times their length: the play about 4 times and the capture about 32 times. No driver of this repository's audio code ran, and no task is ticked. A real device on an emulator machine, one plug in each of the install and stream sessions, a single reading.

## The maintainers' choices for the session

Rule 7 of record 0017, section 5.1, has a high-speed audio device read first on a machine with no host stack between. For this device the maintainers lifted it: (maintainers: "Lift rule 7: passthrough"). They also said the X4 was plugged in and bound to libusbK with Zadig, and that is what the session was planned on. The binding found before the session differed from that (below). Told so, the maintainers rebound the device themselves: (maintainers: "I rebind it now"). After that the binding was read again, and no stream was made until it read libusbK. No host driver was installed, removed or rebound by the session (rule 5).

Rules 1 to 3 and 6 held unchanged:

- No CX31993 was present (the device check reported it absent) and none was passed through.
- No `isobsize=1` was set: QEMU's `isobsize` and `isobufs` stayed at their defaults, 32 and 4 (QEMU 11.1.0 `hw/usb/host-libusb.c` lines 1770 and 1771, `2d8800a97aed333db7476584db0b7f51e3d35a018fad90ac8b173b9cf2d9e9b7`).
- There was one play and one capture, with no loop.
- `usb-host` had an exact vendor and product filter, so QEMU touched no other device.
- At every step the libusb lines in QEMU's error output were counted. The stop rule was the one the maintainers narrowed in `umone-passthrough.md`: any libusb line other than `libusb_kernel_driver_active: -12 [NOT_SUPPORTED]`, a guest silent for 60 s, or a USB warning or error in the host's System log stops the session.

The guest's audio driver was decided under the maintainers' standing instruction (`AGENTS.md`, "How work is done"), not by the maintainers. It is usb-wdm-free's `uac2` image for 98 SE and ME, the control that record 0017, section 5.2, names. The test set's `rdcuuac1.sys` does not claim a USB Audio 2.0 device: its INF lists only protocol `00` (`src/test/audio/uac1/uac1wdm.inf`), and its front end parses with `Uac1Parse` (`src/test/audio/common/uacwdm.cpp`). The guest's hardware wizards for the X4's HID function and for one more function with no driver on the medium (the CDC function is inferred, not read) were cancelled. Nothing was installed for them, as a precaution: another session's guest stopped answering after a HID install.

## What was read

| Item | Identity |
|---|---|
| The device | Creative Sound Blaster X4, `041E:3278`, `bcdDevice` 10.70, high speed, behind a hub `05E3:0610` on the build host. The descriptors are those of the captured set `sbx4` (below) |
| The host binding | Read only, from the device's Plug and Play properties. **Before the rebinding:** the present devnode had service WinUSB (a libwdi INF) and stack `\Driver\WINUSB`, `\Driver\USBHUB3`. A second devnode of the same device under another instance string, bound to libusbK 3.1.0.0, was not present. Both devnodes record their last arrival at the same second, before the session, and the libusbK one its removal at that same second. **After the rebinding:** the present devnode had service libusbK, stack `\Driver\libusbK`, `\Driver\USBHUB3`, status OK and no restart pending (DevNodeStatus `0x0180600A`). It read the same after the session, and again some minutes later (the host's reads after the session, `4b676bc81d72f0a393dfe903bac7773bc1551f884f6390b4a1d360fb5e6c0f55`) |
| QEMU | QEMU 11.1.0 (commit `e470268ff4`), `qemu-system-i386.exe` `dbbf7242e5b0d295e54336c69034a266ee1cc117d7ac6e3060e38bb61651200b`, its `libusb-1.0.dll` `9858e2381221619e26a78a2824e5970c2a7ec48cdb75071c19eb7b61baa268e2` (libusb 1.0.30.12037) |
| The guest | Windows 98 SE (4.10.2222), xHCI98's base image `win98-clean` (`827f89f593c70f0cc310dd3a73b8c8f5c4ddebfb45c2ed5aed4fb876150d56ee`), only read, on a qcow2 overlay deleted after (its folder absent in the host's reads after the session). `-machine pc -cpu pentium3 -m 256`, headless, `-audiodev none` |
| Controller and its driver | `qemu-xhci,p2=4,p3=0`, with rdc-usb-windows's xHCI test build, the one `umone-passthrough.md` used: `rdcuxhci.sys` `44eada6cd4cc5cb6f706120dbacea3732b6cd8b9a57a8b9ac8bca4e00c862c1a`, `rdcuxhci.inf` `6b5d0d76b46de04915ce75650a5daa95f47040c722ac83c613ef23ddd8a63734`, `rdcuhlpr.sys` `a1a449bc195706534afd31ce4672944c4f3d0ca65c451a7c71e0a1bd1fe849fe`. It was installed by 98 SE's hardware wizard on the controller before any plug; after the restart the guest's debug output shows its root hub's device objects created |
| The audio driver | usb-wdm-free at `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b`, `free/audio/uac2/w98se-me`: `uac2wdm.sys` `934db4cff1fe8ce24ea2cfc3c350012c07b717b8cd9a17f4c19ae849eabb38bb` and `uac2wdm.inf` `7fe359ac89183d33ed2d6dfd6c64d824b3bf67237b60f48a08b3c2d6e2e66735` (version 0.1.12.0). The hardware wizard offered it for the device's first "Sound Blaster X4" devnode as "USB Audio 2.0 (wdm-free)" and installed it. The wizard asked for no file; the Windows CD was asked for afterwards, for `ks.sys` (the kernel streaming files) |
| The test program | `WT.EXE`, the wave test program of the earlier audio sessions (not tracked): its device listing, `play` with a 1 kHz tone, and `rec` with a measure of each channel |
| Host-side records | Kept outside the repository: QEMU's error output (`295c32834bc3be0fa7ec93b5e68d73dd7a7af7259f34c32ff9ba14157618a4e5`, the same 32 lines in both sessions), QEMU's trace of `usb_host_*` events and the `pcap` capture. For the install session: trace `4c7a2f6961770d90ed3a95bf23e0aeddbbe7145fdbb3e11e2e81e65369ae69d0`, capture `67ecf96aaf679d8572f03dfc8956611bdeed8d32b818cff60cd28420587055a1`, steps `97b3cb0fc83bc8225e8f6b515f812b7f55aedd2bc13fb43599b73c0a35a174d6`. For the stream session: trace `40ad56f6e98e1ea9e81515029cb3be074bfa94c1e13661d67b4a0832b141329a`, capture `1c1e599fb5b20e7e2ab2247bc50e3d6a73b4acb1ec7ad1e26c50c7156a0701a6`, steps `e21626de6e357b76b39ea7a1a3072812de6e752f1807814289f56612d1931d3f`. The host's reads: the device properties before (`306815b60b52bf160dac57210359ce6ed00e54c6c78ed5c0f8366912a652ca7b`, `3042fa8052e17d75b7d94cb55df61f15e39aba3b81f271302e04342778f8eb5a`), the binding watch (`0ea89d94dcc40110a1dcb1cbdc608bb72df65fb744e523a07724865705072f5c`), and the System log after (`a397d05191cdfa0493261b4654784675763c8ef4382a9e1873c1251400b28aed`) |

## The descriptors on the build host

This read came before the guest, while the device was still on WinUSB. It used the same `libusb-1.0.dll` and only standard `GET_DESCRIPTOR` requests: device, configuration, device qualifier. It sent no string, class, vendor or SET request; it claimed interface 0 and released it. The report is `1fe54fc360a1de447fae23bcf7c67fbce7bed0ff06da6d9bf46490b420d7fa93`, and libusb's own debug log `87ecb41671c9a53a0c99b15e8279196698f7a3aa3deb707180a24ca72e9b917c`. Every request returned at once with the length asked for.

The three replies are equal, byte for byte and by SHA-256, to usb-wdm-free's captured set `sbx4` (`src/audio/uac2/testdata/sbx4` at the commit above):

- the device descriptor, 18 bytes, `6a340ec6e5a54666c2fdba954773e56eac4014561a89c2a21bd60c109ef2e884`;
- the configuration, 1,143 bytes, `89f0b2b70a9be2ddfd9bacb587db7426b8ac5d14727f7e42b6b21111fdafa7e7`;
- the device qualifier, 10 bytes, `f5aaffc6b16cc1c7a37e76ca4a227f3fec59f1933c8b29385c2b7a6a89568ff4`.

In both guest sessions the capture holds the device descriptor and the whole 1,143-byte configuration as the device returned them to the guest, again equal to the set.

## What happened in the guest

| Step | What was read | libusb lines other than the one ignored | The ignored line |
|---|---|---|---|
| Install session: before the plug | The guest's desktop and its command agent; `WT.EXE` listed no wave device | 0 | 0 |
| The plug | QMP `device_add` accepted at the first try. QEMU's `info usb`: "Port 1, Speed 480 Mb/s, Product Sound Blaster X4" | 0 | 32 |
| The driver | The wizard installed `uac2` for the first X4 devnode; the wizards for a second X4 devnode and for "USB Human Interface Device" were cancelled; then the kernel streaming files came from the Windows CD. `WT.EXE` listed one wave input with no formats and no output. The device was unplugged and the guest restarted | 0 | 32 |
| Stream session: the plug | The same plug on a new start of the same overlay. The two cancelled wizards came again and were cancelled again. `WT.EXE` listed two wave outputs, "Sound Blaster X4 (wdm-free)" and "... 2", one wave input and one mixer | 0 | 32 |
| One play | Output 0, 48 kHz, 2 channels, 16 bits, 1 kHz, 3 s: open 0; 144,000 frames written and played to position 144,000; **12,855 ms**; close 0 | 0 | 32 |
| One capture | Input 0, 48 kHz, 2 channels, 16 bits, 3 s: open 0; 144,000 frames; **94,630 ms**, the first buffer back after 3,160 ms (the program prints the time from the first buffer to the end, 91,470 ms); close 0. Each channel: RMS 2.2, peak 11, 0 glitches. Nothing was connected to the input, so it is near silence, and the measured frequency means nothing | 0 | 32 |
| The end | QMP `device_del`, then `quit`; the host listed no QEMU process of that id (the host's reads after the session, above) | 0 | 32 |

QEMU's trace of the stream session, counted by the guest's alternate settings:

| Stream | Requests from the guest | Completed by QEMU | Other |
|---|---|---|---|
| Play: interface 4, alternate 1 | 23,993 isochronous OUT packets of 24 bytes to endpoint `01`; 12,520 IN packets of 4 bytes to the feedback endpoint `83` | Of the OUT packets, 1,664 with 24 bytes taken; the rest went to QEMU's `usb_host_iso_out_of_bufs` (22,329, all on endpoint 1). Of the feedback packets, 749 came back with 4 bytes, the rest empty | 13 starts and 12 stops of each ring; no completion with a status other than 0 |
| Capture: interface 5, alternate 1 | 184,380 isochronous IN packets to endpoint `81` | 6,033 with 96 bytes (579,168 bytes in all, for 576,000 asked); 178,347 empty | 96 starts and 95 stops of the ring; no completion with a status other than 0 |

Both alternates were set and reset with no libusb error. An earlier session with the Play! 2 on the same QEMU stopped on `libusb_set_interface_alt_setting: -1 [IO]` at the return to alternate 0 (that session's notes, not a tracked record). That line did not come here, and why was not read.

**What the counts mean, as far as the source reads.** In QEMU 11.1.0's `hw/usb/host-libusb.c` (hash above), `usb_host_iso_data_out` (lines 731 to 741) looks for a transfer of the endpoint's ring that is not yet full. When every transfer of the ring is still in flight, it traces `usb_host_iso_out_of_bufs` and returns. The guest's packet then completes without its data reaching any transfer to the device. So about 93 per cent of the play's packets, 22,329 of 23,993, carried no data to the host. The 1,664 that were taken hold 39,936 bytes, about 0.2 s of the 3 s. Whether those reached the device's output was not read: no one listened and nothing was looped back. The guest's driver and `WT.EXE` saw the whole stream played.

The slow streams and the full rings fit the cause that the notes of a diagnosis of the Play! 2 sessions (not a tracked record) found on this QEMU. That cause has not been read in this session's logs. In those notes, on Windows QEMU reaps libusb's completions from a timer: every 10 ms while control, bulk or interrupt requests are in flight, and every second otherwise. Isochronous transfers are not counted. Inferred, not read here.

**The host around the session**, only read, nothing changed:

- **The device check** of the session devices was the same before and after: the Play! 2, Brio 100 and BD drive at OK on WinUSB, the CX31993 absent, and the Bluetooth device `0E8D:7925` present and never passed.
- **The X4's binding** was libusbK, status OK, before the stream session and after it.
- **The System log**, as saved, names no USB driver or device in its errors and warnings for the 60 minutes before the end. Its providers are the firewall, DistributedCOM, WLAN autoconfiguration, the Service Control Manager and Application Popup; the Application Popup 56 entry has no message. The last of them came about a minute before the install session's plug, and none came after.

## What this does not show

- Whether any sound came out of the X4, or whether the 1,664 packets QEMU took reached its output: no one listened and nothing was looped back.
- A capture of a real signal: nothing was connected to the input.
- A stream at its own rate: the play took 4.3 times its length and the capture 31.5 times.
- The S/PDIF output (wave output 1), the other formats and rates, the mixer, volume, the HID and CDC functions: none were read.
- Any driver of this repository's audio code: `rdcuuac1.sys` does not claim the device, and the merged audio core of record 0017, section 4, has no driver build yet. The xHCI test driver of rdc-usb-windows did run; this is extra evidence for it, and it has its own records.
- A stream on WinUSB: no stream was made while the device was on WinUSB.
- A repeat: one plug for each session, one play and one capture, single readings.

## The 98 SE EHCI on the audio rig

Two single emulator readings with the real X4, `final.realdev.w98se-x4-ehci-rec` and `final.realdev.w98se-x4-ehci-d5`, on the 98 SE base that holds NUSB 3.3e with the rig's `usb-ehci` (ICH4, 8086:24CD). Both failed the same way: the wizard installed `usbehci` from NUSB's `USB2.INF` (`screens/b2-w004-wizard.png` shows the 24CD driver from USB2.INF, `b2-w005-wizard.png` its location, `C:\WINDOWS\INF\USB2.INF`) and `rdcuehci` never started. NUSB's INF names that id and has `PCI\CC_0C0320` at `rdcuehci.inf`'s rank. The RTL8157 98 SE readings on `w98se-nonusb.qcow2` with `ich9-usb-ehci1` and its three UHCI companions: `final.realdev.w98se-rtl-ehci` exited 2 on `real-enum`, and its repeat `final.realdev.w98se-rtl-ehci-r2` passed all nine rows (QEMU 480 Mb/s, `Enum\USB` holds an instance, exit 0) with `rdcuehci` started. The rig's lone `ich9-usb-ehci1` is unread. The rig now uses `ich9-usb-ehci1,id=xh` on 98 SE and the no-NUSB base is required; the new self-test cases pin the per-system controller and `--cdrom`. Host self-test only; the X4 on 98 SE has not been read again.

## Windows 98 SE EHCI after the configuration fix

`final.realdev.w98se-x4-ehci-f10` is a single emulator reading with the
real X4 at 480 Mb/s on QEMU ICH9 EHCI, the no-NUSB base and the 98 SE CD.
The controller image from rdc-usb-windows at `8a03ad33` serves the
filtered configuration to the function. `screens/b3-w004-wizard.png`
shows the native wizard selecting `RDCUAUD.INF`. `serial-b3.log` gives
`ntmp=rdcuaud.sys problem=0 ... started=1` on MI_03, followed by
`G FIND name=rdcuaud started=1 seconds=101` and
`G WAVE out=0 in=0 ours_out=0 ours_in=0`. Both WinMM opens returned 2
with device `none`. `debugcon-b3.log` gives zero for both
`PcRegisterSubdevice` calls (Wave and Topology), both physical connections
and the start callback. No stream was opened.

The base's FAT listing and `SETUPLOG.TXT` show `WDMAUD.DRV`,
`WDMAUD.SYS`, `SYSAUDIO.SYS`, `KMIXER.SYS`, `KS.SYS`, `STREAM.SYS`
and `PORTCLS.SYS` on disk, along with `STREAMCI.DLL`, `KS.INF` and
`WDMAUDIO.INF`. `KSPROXY.AX` is absent from the base listing.
The base's `SYSTEM.INI` `[drivers]` lists the wave mapper and ACM entries,
and no `wdmaud.drv` mapping. The inbox `[WDM.UpdateInis]` actually
removes legacy `wdmaud.drv` mappings. The relevant checks are the
multimedia registration under `MediaResources`, the WDM software nodes
and service, and the KS interfaces. A scan of the base `SYSTEM.DAT`
finds the `MediaResources` and `DeviceClasses` root names but no
`wdmaud`, `sysaudio` or `kmixer` strings. These observations describe
the starting image. The f10 run's `logs` folder is empty and its
`poweroff-regs-*.txt` hold QEMU CPU registers. The overlay was removed.
The f10 run therefore cannot show the post-install registry, including
X4 Audio/Render/Capture/Topology and their interface metadata.

The 98 SE leg went directly from the devnode starting to the first
WinMM query and powered down without a post-install startup. The same
X4 on 98 SE under usb-wdm-free earlier in this record had no wave output
on its install boot and gained two outputs after a restart. The f10
product INF already queues the inbox `WDM_SYSAUDIO` command. The inbox
`WDMAUDIO.INF` installs the software stack and includes
`KS.Registration`. The inbox `WDMA_USB.INF` also uses
`DDInstall.Interfaces` on 98 SE. That is a native wizard path, unlike
the XP rig's manual install that omitted `DIF_INSTALLINTERFACES`.
The identified rig gap is probing before system audio readiness. The
guest evidence still leaves open whether f10's SysAudio setup ran and
whether the X4's proxy metadata was populated.

A single no-device control on an overlay of that same 98 SE base
confirmed the baseline with live queries. Before registration,
`wave_key_status=0` with no Wave subkeys, `Services\wdmaud` and the
KSProxy COM server returned status 2, and SysAudio and KMixer had zero
started devnodes. In this control, queuing the product INF's inbox
`WDM_SYSAUDIO` command and restarting consumed the RunOnce value, but
left the same baseline state except for a SysAudio interface owned by
`swenum.sys` with `active=0`. WinMM still reported zero in both
directions. This controls for running the command in advance on a
guest with no audio hardware.

On that control overlay, the shell restart shut down the install QEMU
and a cold start in a new QEMU process reached the poller. The later
`serial-cold-stream.log` showed `KSPROXY.AX present=1`, the
`Services\wdmaud` image path, the `ksproxy.ax` COM server and the
SysAudio interface `active=1`. This verifies that the cold boot can
complete the inbox registration on this base. There was no X4 attached.

Record [0065](../design/0065-win98se-audio-rig-stack.md) keeps the native
wizard, logs multimedia and KS registration, waits for both RDC WinMM
directions and allows one normal Windows restart after successful
driver start. The next boot reuses the overlay in a new QEMU process and
attaches the X4 once. A warm restart in a single QEMU process stalled at
the Windows logo in the no-device control. The f10 images and INF are
used again.
The host audio rig self-test, the guest tool build with MSVC 6.0, the
audio INF check, the audio core and front-end suites, and the x86 and
amd64 audio image build and import checks passed. The real X4 repeat
is recorded below.

## Windows 98 SE EHCI with the post-install restart

`x4w98.realdev.w98se-x4-ehci-r1` is a single emulator reading with the
real X4, the no-NUSB 98 SE base, its matching CD, and ICH9 EHCI with
the same controller image as f10. The audio wizard selected RDCUAUD.INF
(`screens/b3-w004-wizard.png`) and finished (`b3-w005-wizard.png`).
Later screens show the X4's separate modem wizard. There is no KS file
copy or skipped file in the saved wizard actions. The rig waited for
WinMM and made its cold restart. `result.json` still reports wave
out=0 and in=0. No capture or playback was attempted.

Both `debugcon-b3.log` and `debugcon-b4.log` report success for
PortCls Wave and Topology port creation, initialization and subdevice
registration, both physical connections and the start callback.
After the plug on the cold boot, `serial-b4.log` records two active RDC
Audio interfaces and one each for Render, Capture and Topology. Wave
and Topology have the KSProxy CLSID and RDC friendly name. The Wave
MediaResources entry names wdmaud.drv. WDMAUD.SYS, SYSAUDIO.SYS and
KMIXER.SYS are on disk, but WDMAud's ImagePath, KSPROXY.AX and the
proxy's InprocServer32 are absent. The WDMAud and virtual category
counts are zero. The SysAudio category has one active SWENUM interface
after driver start and zero active interfaces after the wait. The
SysAudio and KMixer devnode-start counts are zero. The old RunOnce
probe shows its key present with no readable WDM_SYSAUDIO string.
These observations leave the software device installation incomplete.

The packaged RDCUAUD.INF differs from the source only by its DriverVer
stamp. Its 9x section registers the per-device WDMAud mapping and
queues SysAudio directly. The base's WDMA_USB.INF [USBAudio] also
invokes KS.Registration, which copies and registers KSProxy, and
WDMAUDIO.Registration, which queues SysAudio. The RunOnce target
[WDM_SYSAUDIO.Interface.Install] writes the SWENUM interface metadata.
The separate [WDM_SYSAUDIO] install in WDMAUDIO.INF writes the WDMAud
service and queues KMixer and the synths. The INF omission explains
why the RDC install can finish with no proxy or working system audio
stack. The saved logs do not identify the point at which the SysAudio
device install stopped.

A 7-Zip listing of the base and its WIN98 cabinet set confirms
that DRIVER11.CAB supplies KSPROXY.AX, DRIVER16.CAB supplies WDMAUD.DRV,
and DRIVER20.CAB supplies WDMAUD.SYS, SYSAUDIO.SYS and KMIXER.SYS.
The CD was mounted
in the failing run. The CAB files were available, and the driver's
PortCls start completed. The WDM audio installation was incomplete.

Record [0066](../design/0066-win9x-wdm-audio-install.md) uses the 9x
OEM AlsoInstall syntax for the two inbox sections. The rig offers the
mounted CD as a copy source and reports the setup source and the
actual result of the registry value queries. The real X4 repeat is
owed with those changes.

On the build host, check-midinf passed 72 checks and caught all 36
altered copies. The catalog and DriverVer checks passed. The audio rig
self-test passed, including its CD source check and the XP leg. MSVC 6.0
built the guest probe, and the x86 and amd64 PortCls builds passed their
import checks, including both Windows 98 import floors for x86.
The PortCls front-end host suites test-aufe and test-aufw passed on
each of their compiler legs and caught every altered copy.

### 98 SE controls with emulated USB audio

Separate overlays of the same 98 SE base used QEMU's USB Audio 1.0
playback model on the inbox UHCI driver. A test-only hardware ID
selected the RDC INF, and the probes did not open a stream. The
original INF started rdcuaud, with KSProxy still absent and WinMM
counts at zero on the install boot. In a second control,
Include and Needs in the 9x DDInstall asked for ks.cat on the RDC
audio disk (copy prompt in b3-w002-copy-files.png). This control
ended at the copy prompt. In the AlsoInstall control, serial-b3.log
shows KSPROXY.AX copied and its COM server registered on the install
boot. Before the cold-boot plug, serial-b4.log lines 19-21 show the
WDMAud ImagePath and a started KMixer, with SysAudio still stopped.
SysAudio starts after the plug (line 66). WinMM exposed one RDC
playback endpoint (line 48, out=1, in=0), with the WDMAud KS category
still at zero. The model has only a render endpoint.

## Windows 98 SE EHCI with AlsoInstall

`x4w98.realdev.w98se-x4-ehci-r2` is one emulator reading with the
real X4 on ICH9 EHCI. Each run's host.log line 1 records a separate
overlay of the same named no-NUSB base. The r2 pre-plug snapshot
(serial-b3.log lines 7-24) shows no KSProxy file or COM server, WDMAud
ImagePath, or started SysAudio or KMixer. This provides no evidence
that an earlier audio install carried over to r2. The real run used
the shipped AlsoInstall section. The playback control used the same
two inbox sections with a test-only model ID, QEMU USB Audio 1.0 and
the inbox UHCI driver. It had no auxiliary X4 functions to install.

| Phase | r2 real X4 | AlsoInstall playback control |
|---|---|---|
| Install boot, after audio start | serial-b3.log lines 40-43 give problem=0 and RDCUAUD.INF [RDCUAUD]. Lines 57 and 69-81 give the proxy file and CLSID, WDM_SYSAUDIO and ImagePath status=2, no SysAudio or KMixer, and active RDC render and capture. Line 89 gives WinMM 0/0. | serial-b3.log lines 34-57 give the proxy file and CLSID, no ImagePath or started SysAudio or KMixer, and active RDC render. Line 66 gives WinMM 0/0. The older WDM_SYSAUDIO probe reported key status, so its status=0 and data=- cannot establish whether the value was queued. |
| Restart | host.log lines 37-44 show the modem wizard being walked, restart requested at 1481 s, and QEMU exiting at 1510 s before a new process starts. The QEMU command uses reboot=shutdown. | host.log lines 29-33 show the audio setup box and a separate QEMU start after the restart. |
| Cold boot, before plug | serial-b4.log lines 22-25 still show WDM_SYSAUDIO and ImagePath status=2, KSProxy registered, and both software devnodes stopped. Lines 32-39 show the KS counts from before the plug at line 43. | serial-b4.log lines 19-21 already show the WDMAud ImagePath and KMixer started, with SysAudio stopped. |
| Cold boot, after plug | serial-b4.log lines 45-53 show RDC started immediately, problem=0, with the same INF and match. Lines 89-91 and 138-140 show active RDC render and capture after start and after waiting. ImagePath stays absent and both software devnodes stay stopped (lines 128-131). WinMM stays at 0/0 (lines 99-111). | serial-b4.log lines 48 and 64-66 show an RDC output and SysAudio now started. |

The r2 debugcon-b3.log and debugcon-b4.log lines 55-64 both show zero
statuses for port creation and initialization, Wave and Topology
PcRegisterSubdevice, the render and capture physical connections,
and the start callback. The cold boot did start the installed
driver and publish both KS directions. The missing step is the inbox
SysAudio software device install. On this 98 SE media,
WDMAUDIO.INF [WDMAUDIO.Registration] queues WDM_SYSAUDIO for
streamci's StreamingDeviceSetup. The resulting [WDM_SYSAUDIO] install
adds the WDMAud service and queues KMixer through [WDM.AddReg.Install].
The missing RunOnce value alone cannot show whether the command was
ever queued or whether it ran and failed.

The audio wizard selected RDCUAUD.INF (screens/b3-w004-wizard.png).
The later wizard is for the X4 modem (b3-w006-wizard.png). At the
restart it is still on the driver-not-found page. The screenshot
b3-w009-copy-files.png actually shows the E0POLL console warning over
that wizard. The watcher's copy-files label does not identify a
Windows CD prompt. On b4 the same modem wizard reopens
(b4-w001-wizard.png) and stays open to b4-end.png. The saved screens
show no inbox file prompt. The X4 restart overlapped native Plug and
Play while the playback control had no modem wizard. That is the
observed ordering fault. Its role in the missing software install
remains a hypothesis until the real-device repeat.

Record [0065](../design/0065-win98se-audio-rig-stack.md) now waits
for the setup dialogs before requesting the restart and closes the
poller before invoking it. The cold boot logs the software devnodes
and waits for WDMAud registration and for dialogs before attaching
the X4. The WinMM gate still requires both directions before a stream.

On the build host, check-midinf passed 75 checks and caught all 40
altered copies. The rig self-test, catalog, DriverVer, roadmap and text
checks passed. MSVC 6.0 built the guest probe, and both MIDI images
passed their import checks.

A single restart smoke test booted a fresh overlay of the installed
playback control with no USB audio device attached. It used the rig's
restart and cold-boot waits. The first QEMU process exited cleanly after
the restart marker (serial-b3.log line 50). The next QEMU process logged
WDMAud ready and the hardware dialogs clear (serial-b4.log lines
50-52). This exercises the restart and waits on 98 SE. The X4 repeat
and MIDI setup on 98 SE and ME remain to be read.

## Windows 98 SE ICH9 EHCI topology-first reading (fix1)

Single emulator reading, job sweepfix-x4-w98se-ehci-fix1. QEMU ICH9
EHCI passed through the physical Creative Sound Blaster X4 (041E:3278)
at high speed via usb-host. The guest used the x86 rdcuaud E9 build
from 794f0e51. The class INF, EHCI payload, and WinMM probes matched
the pre-fix r2 reading. Both subdevices and both physical connections
registered successfully, with Topology first (debugcon-b4.log,
lines 81-86).

The install boot saw capture only. On restart serial-b4.log, line 175,
reported one RDC wave input and one RDC wave output. At lines 180-183,
48 kHz stereo playback opened and completed 960000 bytes in 5365 ms
with a clean reset and close. This measured WinMM buffer completion.
There was no analog loopback. The single reading leaves timing and the
effect of the order unresolved.

### Capture rig limit

Capture opened and started at 48 kHz stereo, then delivered 259240 of
960000 bytes in 50002 ms before a clean reset and close (serial-b4.log,
lines 177-179). The job exited 1 on the capture threshold. The probe
had no loopback input.

The capture log usbhost-b4.pcap counted 100020 successful endpoint
0x81 isochronous IN completions, 97347 empty, with 260740 payload
bytes. The rdcuaud engine and ring received all 260740 bytes and
copied all 259240 requested bytes with zero refusals (debugcon-b4.log,
lines 580-588). This places the missing payload at the QEMU usb-host
boundary and attributes the shortfall to the passthrough rig. An
independent 98 SE xHCI reading with usb-wdm-free's uac2wdm also saw
178347 empty out of 184380 successful IN completions with the same
device and QEMU usb-host. The evidence locates the limit in the
device, host backend or passthrough chain without isolating the exact
component. The native libusb control sweepfix-x4-native-cap was queued
and its result had yet to be read.
