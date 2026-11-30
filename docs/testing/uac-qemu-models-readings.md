# The audio drivers on WINUSB 1.4-pre's models and usb-wdm-free's simulators in QEMU

Readings of roadmap task 7.7 (record 0017, section 5.2; question 359): `rdcuuac1.sys` (the test set's driver, `src/test/audio`) and, as a control, usb-wdm-free's `uac2` image at commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b`, on WINUSB 1.4-pre's QEMU models `dev-uac.c` and `dev-uacx.c` and on usb-wdm-free's usbredir simulators `uac1emu.py` and `uacemu.py`, on Windows 98 SE, 2000 SP4 and XP SP3, under rdc-usb-windows's xHCI driver, and, in a later section, on 2000 SP4 under its own EHCI, UHCI and OHCI drivers. What was not read is listed at the end; it is task 7.7-R. Every reading here is an emulator reading, in QEMU under TCG, each a single reading unless a count is given; no real audio device, no `usb-host` and no driver of the build host was used.

## What was read

| Item | Identity |
|---|---|
| This repository | branch `wt/uacread` from `dev` at `aed8019` |
| `rdcuuac1.sys` | built here by `scripts/build-test.ps1` at `aed8019`: 68,672 bytes, SHA-256 `7a7a98dbb44aa03c631e7d425636519c771c7a20cae9e0107ee52a420741d09d` (the link time is stamped in, so another build has another hash); `rdcuuac1.inf` `57bbb6bd92ccbc9263e1666031e4cdebec416f3fad0fc71b9579e9e489d27687`; every check of the script passed |
| The control | usb-wdm-free's committed `free/audio/uac2`: `uac2wdm.sys` (the x86 image of `w98se-me` and `w2k-xp`, the same bytes) `934db4cff1fe8ce24ea2cfc3c350012c07b717b8cd9a17f4c19ae849eabb38bb`, `uac2wdm.inf` `7fe359ac89183d33ed2d6dfd6c64d824b3bf67237b60f48a08b3c2d6e2e66735` |
| The xHCI driver | rdc-usb-windows, the test build (`-Flavour qemu`) of a branch at `18ccdfa` (its `dev` at `d15e54a` and installer changes; `src/wdm/core.commit` `6e13f166bf989fcb48ff3cdc243f4936be34135a`): `rdcuxhci.sys` 611,726 bytes `44eada6cd4cc5cb6f706120dbacea3732b6cd8b9a57a8b9ac8bca4e00c862c1a`, `rdcuxhci.inf` `6b5d0d76b46de04915ce75650a5daa95f47040c722ac83c613ef23ddd8a63734`, `rdcuhlpr.sys` `a1a449bc195706534afd31ce4672944c4f3d0ca65c451a7c71e0a1bd1fe849fe` |
| WINUSB 1.4-pre's models | `src/tests/qemu/dev-uac.c` `652b085ccf1e0b3a89574fc81e4d7a04451429e96a97c8772c8e876ef768b004`, `dev-uacx.c` `f3b75b7192a75d84c9db85f317e7782b7c707627087ede9310473e98c7242a81`, read as they stand |
| The QEMU of the models | upstream QEMU 11.1.2 (commit `4fc49f46dc95d4a27de2509e7fceb2931e91faeb`), `i386-softmmu`, outside the repository and untracked (question 359), with the two models added to `hw/usb` as their README says. Written for QEMU 8.2, they were moved to 11.1's audio interface by name only (`AUD_*` to `audio_be_*`, the card to an `AudioBackend`, the property table and `class_init` signatures, three include paths); one property was added, `startmute` (default on, the model as written): off, the feature units start unmuted at 0 dB rather than muted at -30 dB, so that a driver which leaves the device's mute alone can be heard. The files as built: `dev-uac.c` `d95ca37cb8438ca7a02510cc391c8810e812f96142fe178bd99a9f721175b535`, `dev-uacx.c` `0edf3dbed720ec745b932bc75d4d49daa96c327e51211afb1e0194f8ab3ace52`; the binary `50de28f304ba348e88a334acaf92cbe7651119d6fd52d6e8395ca4b09d9d1a21`. It has no usbredir, so the simulators ran on a stock QEMU 11.1.0 (commit `e470268ff4`) |
| usb-wdm-free's simulators | at `8f8ad83`: `uac1emu.py` `8f6fabc5139fe9d0473a2c96d8baf10591a1406c696eac38cef4103188777464`, `uacemu.py` `10253833461dc2de3f32cdf881adfbc6564bb26ebcc1061d4ed7cdc5a4d57fae`, over `usb-redir` on a local socket |
| Guests | xHCI98's base images, only read, each on a qcow2 overlay deleted after: 98 SE 4.10.2222 A with NUSB 3.3 (`win98-clean`), 2000 SP4 (`win2k-clean`), XP SP3 (`winxp-base`); the machines of rdc-usb-windows's `tests/guests` (`vm9x.py`, `run_rdcu.py`); `qemu-xhci,p2=4,p3=0`, the device on root port 4 |

How a reading was made: a test program written for these readings (a Win32 console program, MSVC 6.0, not tracked) in the guest plays a sine through `waveOut` (1 kHz, half scale, both channels the same; the duplex and two-stream cases also 440 Hz), records through `waveIn` and fits the recorded tone (frequency, level, a second-difference glitch count, the longest run of zeros, 100 ms windows under half the level), and reads and sets the mixer through `mixer*`, each result on COM1; QEMU's `wav` audio back end captures what the model plays, read on the host (the tone's length, frequency, level, signal to noise, 10 ms windows whose fit is poor, runs of silence inside it, left against right); the model's own counters (`debug=1`: packets, frames, packet sizes, malformed packets, feedback packets) and the simulators' logs (their per-stream verdict: frames per packet, drift, underruns, misframed packets) are read beside them. The second-difference glitch count of a recording does not apply to 8-bit and companded formats, whose quantisation steps exceed its threshold; those counts are not findings.

## Windows 98 SE: `rdcuuac1.sys`

Installed from its INF on the model `usb-uac,uac=1` (full speed, asynchronous playback with a feedback endpoint, capture); `ks.sys` asked for once from the CD; a play before the restart found no sound device (as known issue 10). The first plug of a function, before the driver was installed, was bound by Windows to `WDMA_USB.INF` and failed ("unable to install"), as rdc-usb-windows's issue 0019 has it; the test driver was then chosen from its folder.

| Case | Result |
|---|---|
| Play 48 kHz 16-bit stereo, 3 to 10 s (several) | Played to the end; position reached the length; model: 48-frame packets, 0 malformed; the tone whole but one hole of 14 to 18 ms 30 ms in (as known issue 11) |
| Play 44.1, 22.05, 96 kHz and 8 kHz 8-bit mono | Played, resampled by KMixer to the device's 48 kHz (the model was asked for 48 kHz each time) |
| Play 48 kHz 24-bit | Refused at open (`waveOutOpen` 8, bad format) |
| The model's start state (muted, -30 dB) | Silent until the mixer's master mute was cleared: the driver shows and leaves the device's own mute (Master Mute 1 at first), and its SET requests reached the model (`SET mute unit 2`, `SET volume unit 2 ... -1536` for half the slider) |
| Mute set, then a play | Nothing in the capture |
| Record 48 kHz stereo, 44.1 kHz mono | The model's 1 kHz and 1.5 kHz at -6 dBFS, the frequency exact, no glitch, no window low |
| Feedback at +600 and -600 ppm | Played; the model's packets 48 and 49 (or 47 and 48) frames; the tone at 1000.65 Hz, as the device's clock makes it |
| Adaptive (`feedback=off`) | Played, 48-frame packets |
| Feedback 16.16 in 4 bytes at full speed (`fbfmt=2`) | The stream stopped after about 1 s; the program's buffers were not returned for 8 s (`PLAY stall`); known issue 5's deadline, and the program not released |
| Implicit feedback (`implicit=on`) | No playback device (`waveOut` 0), recording works; v1 does not support implicit feedback (its `uac1desc.c`) |
| Formats `u8`, `s24`, `s24in32`, `s32`, `float`, `alaw`, `mulaw` | Each played and recorded, the tone exact; `s8` playback gave no playback device (the format is not a UAC 1.0 PCM8) |
| Duplex 6 s, two streams 5 s | Both ran to the end; in the duplex the capture exact and the playback with holes of 2 to 130 ms in 3 of 3 runs |
| Unplug while playing | `waveOutWrite` returned 6 at once; Windows went on (3 of 3: the model, the model again, the simulator's headset) |
| `uac1emu.py` profiles `headset`, `async` at +-600 ppm with each sync attribute, `play2`, `logi`, `dacc`, `pcm8`, `float`, `alaw`, `hs` | Each enumerated and played; each stream's verdict `ok`, 0 underruns, 0 misframed, drift under 3.2 frames; recordings at 48 kHz exact where the profile has capture. A profile with a HID interface raised the HID wizard, which had to be closed before the audio function was bound |

## Windows 98 SE: the control, `uac2wdm.sys`

On `usb-uac,uac=2,hs=on`. At the model's default `hsint=1` (one packet a microframe) 6 s of playback took 30.8 s and recording took five times its length; at `hsint=2` twice its length; at `hsint=4` (one a millisecond) real time. The control's playback at `hsint=1` was also silent in the capture though 288,000 frames reached the model; whether that is the driver, rdc-usb-windows's isochronous scheduling at microframe intervals, or the model was not read. At `hsint=4`: plays and recordings as `rdcuuac1.sys`'s, the feedback at +-600 ppm followed, adaptive played, 24-bit and 32-bit formats played and recorded, `fbfmt=1` and `fbfmt=2` stalled as above, implicit feedback gave no playback device, mute silenced. On `uacemu.py`'s `hs24` and `x4full` it played; `x4full`'s stream took 11.6 s for 4 s with gaps to 342 ms.

## Faults on Windows 98 SE

- **WDMAud page fault**, "fatal exception 0E ... in VXD wdmaud(07) + 00002F3C", twice. Once after the model was plugged with `uac=2,pfmt=float`, which the control offers as capture only (no playback device); in a later start the same plug did not fault. Once during a run of plugs and unplugs of `rdcuuac1.sys` formats in which two of the test scripts overlapped, so its cause is not attributed. `uactopo.c` records the same address for a wave filter with a capture pair alone and keeps a render stub against it; with a capture-only function the fault was still seen once in two plugs here. An `implicit=on` plug of `rdcuuac1.sys` (also capture only) once left Windows unresponsive with no fault on the screen; two later plugs of it did not.
- Both readings single; the guest was started again cold after each.

## Windows 2000 SP4 and XP SP3: the control

`rdcuuac1.sys` is for 98 SE only (its INF; roadmap question 231) and was not installed there. The control was installed with `UpdateDriverForPlugAndPlayDevices` on the function's id (2000 asked for a restart; XP did not); on XP the root hub and composite parent were installed from `rdcuxhci.inf` by hand.

| Case | 2000 | XP |
|---|---|---|
| Play 48 and 44.1 kHz, record 48 and 44.1 kHz | Played and recorded, the tone exact; a 10 ms hole 30 ms in | The same |
| 24-bit open | Refused (32) | Refused (32) |
| Mute | Silent | Silent |
| Feedback +-600 ppm, full speed +600 ppm, adaptive | Followed; 48/49 or 47/48 frames; tone 1000.61 / 999.39 Hz | The same (the full-speed case not read before the pause) |
| `fbfmt=1` (high speed, 3 bytes) and `fbfmt=2` (full speed, 4 bytes) | Played to the end but 4 s took 9.1 s, a 40 ms hole every second | Not read |
| Implicit feedback | No playback device | Not read |
| Formats `s24`, `s24in32`, `s32`, rates 44.1 and 96 kHz only | Played and recorded | Not read |
| `float` | No playback device; recording works | Not read |
| Duplex, two streams | Ran to the end, holes only at the start | The same |
| **Unplug while playing** | The program's write did not return and the guest stopped answering its test program; the screen showed the desktop | **Stop 0x8E**, `C0000005` at `0x000B0832`, the screen naming `cdrom.sys` with an address equal to its base (a name the stop screen gives when it cannot place the address); after the restart Windows reported recovery from a serious error |
| `uacemu.py` | The function's driver installed from the found-new-hardware path and a restart, then the function stayed at problem 1 on the next plug: not read further | Not read |

## Windows 2000 SP4 under its own EHCI, UHCI and OHCI drivers: the control

Read after the xHCI series, from fresh overlays of `win2k-clean`, with no rdc-usb-windows driver installed: the controllers are QEMU's `ich9-usb-ehci1` with its three `ich9-usb-uhci` companions (the `ich9` option of `tests/guests`) in one guest, and `pci-ohci` in another, the model on port 1. The control (`uac2wdm.sys`, the same files) was installed with `UpdateDriverForPlugAndPlayDevices` on `USB\VID_46F4&PID_0102`, which asked to restart (once in each guest); the model was plugged again after the restart. `hs=off` makes the device full speed, which the EHCI guest routes to a UHCI companion. Each cell is a single reading from the rig's `meas.py`, with the same test program as above; each plug is one configuration.

| Case | EHCI (high speed, `hsint=4`) | UHCI companion (`hs=off`) | OHCI (`hs=off`) |
|---|---|---|---|
| Play 48 kHz 16-bit 4 s | Ended after 3.25 s for 4 s of audio; the model received 10,784 packets and 517,632 frames and counted 7,146 overruns; the capture's tone was 2.94 s long, 113 of 294 windows bad, holes of 73 to 225 ms among the six listed | 4,004 packets of 48 frames, tone 1000.00 Hz, SNR 91.1 dB, no window bad, one 10 ms hole 30 ms in | Tone 1000.00 Hz, SNR 91.1 dB, no window bad, one 10 ms hole 30 ms in (the first plug's logged counters report only 5 packets and 240 frames, so they are not used as full-play totals) |
| Record 48 kHz stereo 3 s | The 3 s of audio came back in 451 ms; channel 0's 1 kHz exact, no glitch | Exact, 3.03 s | Exact, 3.02 s |
| Feedback +600 ppm | 1007.57 Hz, 2,136 packets, broken as the first row | Tone 1000.61 Hz, packets of 48 and 49 frames | Tone 1000.60 Hz, 48 and 49 frames |
| Feedback -600 ppm | Played, broken as the first row | Not read | Tone 999.39 Hz, 47 and 48 frames |
| Adaptive (`feedback=off`) | Played, broken as the first row | Tone exact, SNR 91.1 dB | Tone exact, SNR 91.1 dB |
| Feedback in 3 bytes at high speed (`fbfmt=1`) | Played, broken as the first row | - | - |
| Feedback in 4 bytes at full speed (`fbfmt=2`) | - | 9.2 s for 4 s, 40 to 44 ms holes about every second | 9.5 s for 4 s, 40 to 44 ms holes about every second |
| Formats `s24` and `s32` | Played, broken as the first row; recording exact | Not read | `s24` played and recorded, tone exact (SNR 85.9 dB); `s32` not read |
| Implicit feedback | No playback device (`DEVS out=0`), recording works | Not read | No playback device (`waveOut` 2), recording works |
| `hsint=1` (one packet a microframe) | Played in 4.06 s; 31,992 packets of 6 frames, tone 1000.00 Hz, SNR 91.1 dB, no window bad, one 10 ms hole 30 ms in; recording took 3.04 s, exact | - | - |
| Duplex 6 s | Capture took 16 s with 56 glitches; playback 18 s with 32 late buffers; 14,736 overruns | Not read | 6.02 s and 6.03 s, capture exact; playback tone 440 Hz, SNR 74.7 dB, one 10 ms hole 30 ms in |
| Two streams 5 s | Both ended (2.4 s and 3.5 s), the capture broken | Not read | Both ended in 5.0 s; 5,025 packets, 0 overruns |

What the logs show and what they do not: at `hsint=4` on 2000's EHCI the model was sent far more packets than the one a millisecond its descriptor asks for (10,784 in a 3.25 s play), with overruns counted by the model, the capture broken and the recording returned in about a seventh of its length; the same device at `hsint=1` played and recorded in real time, with one 10 ms playback hole 30 ms in, the reverse of what 98 SE under the xHCI driver gave (slow at `hsint=1`, real time at `hsint=4`). Whether the fault is in `uac2wdm.sys`, in 2000's EHCI driver or in the model's treatment of `hsint` was not read; `s24`, `s32`, duplex and two streams at `hsint=4` show the same fault and are not separate findings. The full speed readings through a UHCI companion and through OHCI agree with the xHCI-driver readings on 2000 for the cases both have (feedback, adaptive, `fbfmt=2`, implicit feedback). Two earlier runs of the EHCI rows were discarded and redone after a cold start: one script was started twice at once and its file interleaved, and in the other every command returned exit 1 with no output after stopped runs had left commands queued in the guest's agent.

## Windows 98 SE under its own UHCI driver

Not read. The guest installed its UHCI controller from the Windows 98 SE CD and the model (`uac=1`) was plugged on port 1: the first plug raised the composite wizard (installed from `USB.INF`) and then the audio wizard, which chose `WDMA_USB.INF` and failed, "Windows was unable to install the USB Audio Device", error 137 on the next page. In two cold starts after that the plug raised no wizard (the guest listed an Unknown Device), the test program found no playback or capture device (`DEVS out=0 in=0`), and the model was still listed on the controller; a wizard raised at the third start for the Unknown Device, pointed at the test driver's folder, said Windows was unable to locate a driver. Copying the test driver's files into the INF folder did not change the next plug. `rdcuuac1.sys` was therefore not read on UHCI; why was not read (the driver, the first failed install, or how the wizard was driven here).

## Windows XP SP3 under its own EHCI driver

Not read. The control's install, `RDCUDEV update` on `USB\VID_46F4&PID_0102`, had not returned about six minutes after the second try, with "Found New Hardware" on the screen and an empty console window; the cause was not read and the guest was stopped.

## Not read (task 7.7-R)

- UHCI, OHCI and EHCI: `rdcuuac1.sys` and the simulators on none of them; 98 SE and XP on none of them (the two sections above); 2000 only through the ICH9 EHCI with its UHCI companions and through OHCI, not the PIIX3 UHCI alone, and the control only.
- XP: the rest of the control's configurations; the simulators.
- 2000: the simulators past the install.
- `dev-uacx.c`: on 98 SE `kind=badd` (UAC3 BADD) and `kind=multi` (MIDI) enumerated and no driver bound, as neither driver claims them; `uac3`, `midi2` and the vendor kinds not plugged; MIDI was out of these drivers' reach.
- `rdcuuac1.sys` at a 44.1 kHz-only and a 96 kHz-only device (`ratemask`): those plugs ran in the overlapped series and are not counted.
- Volume in decibels: the models log the request; `dev-uac.c` does not apply the volume to what it plays, so the level in the capture does not show it.
- Replug while streaming, frames against the device clock by drift of the stream position beyond the ppm cases above, the DOS driver.
- Where the 98 SE slowdown at microframe intervals, the WDMAud fault, the 2000 hang and the XP stop come from. None of these was taken to a WINUSB 1.4-pre comparison: the drivers read are usb-wdm-free's and rdc-usb-windows's, not code from WINUSB.
