# USB Audio 3.0 and BADD on QEMU's models in guests: record 0090

Readings of `rdcuaud.sys` and `rdcuaud.inf` on QEMU's `usb-uacx` models of USB Audio 3.0, `kind=badd` (a BADD generic I/O function) and `kind=uac3` (a full 3.0 function), on Windows 98 SE, Windows XP SP3 and Windows 10 22H2 x64. Every reading is an emulator reading (QEMU's model of the device, the guest in QEMU), each a single reading. No real USB Audio 3.0 device was used.

## What was read

| Item | Identity |
|---|---|
| This repository | branch `wt/uac3`: the driver sources, the INFs and the rig files of the commit that carries this record |
| `rdcuaud.sys`, x86 (98 SE and XP) | built by `scripts/build-aufe.ps1` (MSVC 6.0 with the Windows 2000 DDK): 126,144 bytes, SHA-256 `90ac9e3051fb1c79b7b4f74219fa53328d8fc7253e5d06efcbc228fd2b199cf1` |
| `rdcuaud.sys`, amd64 (10 x64) | WDK 7.1, built the same way, then signed with a throwaway rig certificate (`tests/guests/signing`, record 0053) and test signing set in the guest: signed image SHA-256 `7e7bb67d43391e51b34db5489b631ab2a70960e3a3340d262b759a98f8c550c5`, `rdcuaud.cat` `c13a1692570b82230bd2c471e9f57d2d0c884d3eef2ba9ef6f89a7456aaefb48` |
| `rdcuaud.inf` (all three) | the repository's INF with its `DriverVer` date filled in: `de3c77ceb17fc6760e152714e9e9a298e2630ae35de132cb588b755a40936ad9` |
| Guest program | `audgd.exe` (`tests/guests/audio/audgd.c`, MSVC 6.0): `845ab1f1f1f16435107fe97d8622965ce515df8989b38898918dcc0becdaec25`; the installer `midiinst.exe` `2465ec401504fe22bc06f7b43ad6c7b19488de72cc2bd59651f75f21755d2794` (XP), `midiinst64.exe` `b1acbbafa5241ea993a9720f3327cf56880c66341cdd00268626b7ad251ffbde` (10 x64) |
| The model | `usb-uacx` of the shared model tree (`qemu-rdcmodels`, branch `rdc-models2`, which had `kind=badd` and `kind=uac3` from WINUSB 1.4-pre's test devices, record 0017), with the `startmute` property and the per-stream statistics of the `qm-uac` branch merged on its own worktree (`qm-uac3`, commits `33bfdd5` and `a1dd05e` over `7a1ff11`); QEMU 11.1.2, `i386-softmmu` SHA-256 `96be2dea336f6ff94c56f9d0fb1915483ef88383a3cc9c99783dd467148aa0f4` (98 SE), `x86_64-softmmu` `bc9a902e0e39859abc2000902c08dceb27b5323cde1ea5f912bf15ff5177809c` (XP and 10, WHPX), built without slirp and fdt; the model starts unmuted (`startmute` off) |
| Guests | 98 SE: the base without NUSB, over rdc-usb-windows's EHCI driver (ICH9 EHCI, no companions); XP SP3: xHCI98's `winxp-base`, its own `usbehci.sys` (`usb-ehci`); 10 x64: the Windows 10 Pro 22H2 base, its own `usbehci.sys`; each on an overlay of a read-only base, deleted after |
| Rig | `tests/guests/audio/run_audg.py leg --device badd|uac3` with `audmodel.py` for the model's rows and `audgd.c` extended with a mixer command; each reading's checks are `run_audg.py check <folder>` |

How a reading was made: the package is staged (98 SE: the INF copied into `C:\WINDOWS\INF`; XP: `SetupCopyOEMInf`; 10: a first start adds the throwaway certificate and test signing, a second stages the package); the model is plugged by QEMU; on 98 SE the guest's own wizard binds it from the INF, on XP and 10 the INF's model is installed by hand on the function (as the other audio readings: the wizard of XP is not driven, and Windows 10's rule lists the hand-picked id only). The guest then lists its wave devices, records 5 s, plays 5 s of a 1 kHz tone, reads and sets its mixer (mute, unmute, two volumes) with a muted tone between, plays 8 s during which the host unplugs the model, plugs it again, finds the driver started, records 3 s, plays 3 s and reads the mixer. QEMU's `wav` back end keeps what the model was played (one file for each plug), the guest's lines go to COM1, and the model logs its requests.

## Results

Each cell is every check of `audmodel.py` and the audio rig's own passing, from the final build above (each cell one reading; the XP `kind=uac3` cell is its second reading of the final build, the first having missed a tone's mark in the rig, with no sound or driver fault).

| System | `kind=badd` | `kind=uac3` |
|---|---|---|
| Windows 98 SE | Passed all rows | Passed all rows |
| Windows XP SP3 | Passed all rows | Passed all rows |
| Windows 10 22H2 x64 | Passed all rows but one NOT READ (below) | Passed all rows but the same one |

- **Binding.** On 98 SE the wizard bound the BADD function to `rdcuaud.inf` by its own class lines (the device was named "USB Audio 3.0 device (RDC)", the INF's `%Generic3%`). On XP the composite parent gave the function the compatible ids `USB\Class_01&SubClass_20&Prot_30`, `USB\Class_01&SubClass_20` and `USB\Class_01` for the BADD model (its IAD's function subclass is 20h) and `USB\Class_01&SubClass_01&Prot_30` for the full one; Windows' own `wdma_usb.inf` matched `usb\class_01` (a lower rank than the INF's lines) and took the function as "USB Audio Device", which had problem code 10, until the rig installed `rdcuaud.inf` by hand. On 10 x64 the function belonged to Windows' own `usbaudio.sys` (problem 10 there too, the model being one it does not serve) until the hand-picked model was installed.
- **Wave devices and the mixer.** One playback and one capture device on each system ("USB Audio (RDC)" on 98 SE and XP, "Speakers (QEMU UAC3 BADD)" and "Microphone (QEMU UAC3 BADD)" on 10, which names them by the product string). The mixer lists volume and mute controls for the playback and recording lines; every set was accepted and read back (the volume to the driver's step, e.g. 32768 read back as 32845 on the speaker line). On 98 SE and XP the model logged the mute and volume requests (for example `SET mute unit 2 ch 0 = 1`), and a tone played while the playback mute was set was silent in the model's audio file (rms 0.0) and a tone after unmute was 1 kHz at about 1,414 rms. On Windows 10 the mixer controls are the audio engine's: the mute silenced the tone in the engine and the model logged no request (the check is NOT READ, with that reason).
- **Playback and recording.** A tone of 1 kHz, 5 s, 48 kHz 16-bit stereo, was in the model's file at the level written (rms 1,413 to 1,414; on 98 SE about 750 in the first window, half the level: a part of the window silent, the emulator's speed, as `uac-qemu-models-readings.md` records for 98 SE) and the recording of 5 s returned the model's 1 kHz sine at peak 16,384 (-6 dBFS). The 3 s recording and tone after the replug took about 3.1 s and 3.0 s in the guest on every system; the first 5 s recording and tone took about 5.1 s on XP.
- **Unplug and replug.** The model was unplugged 3 s into an 8 s tone: the guest's `waveOutWrite` wait ended (done, 3.0 to 3.9 s) and Windows went on on each system. After the replug the driver started again within 3 to 5 s, the wave devices came back, a recording gave peak 16,384 and a tone gave 1 kHz.
- **A function configuration without its IAD** (XP, and 10 x64 by the same driver path): reading 1 on XP failed to start the driver (problem code 10): the start probe printed the configuration the function was given, 68 bytes where the device's is 76, the IAD taken out. `rdcuaud3.c` took the BADD profile from the IAD only and `rdcuaufn.c` demanded the IAD to find the function's interfaces, so both attached `RDCUCL_E_PARAM`. Fixed in both (record 0090, section 4); the vectors carry the 68 bytes as dumped.
- **Rig faults found and fixed on the way** (not driver faults): the desktop template gate of the rig failed on screens of this machine's QEMU (the readings of the models take any desktop screen as the desktop); XP's `D:` was a drive of the base with no medium (letter `E:` first); Windows 10's own xHCI driver does not start on QEMU's xHCI (problem 10), so the 10 x64 readings use its EHCI; the model's audio file starts again at each plug, so each plug's file is kept apart; the older model build starts muted and a Windows 10 mixer cannot clear it, hence the `startmute` property.

## Host suites and checks

| Run | Result |
|---|---|
| `scripts/test-audio.ps1` | passed; 187 of 187 altered copies caught (MSVC 6.0 /Od); the 68-byte no-IAD vector, its refusal vector for a function with class-specific streaming descriptors and their mutants included |
| `scripts/test-aucore.ps1` | passed on MSVC 6.0 and Open Watcom 2; 51 of 51 altered copies caught on each |
| `scripts/test-aufn.ps1` | `rdcuauft` 495 checks, 0 failures on MSVC 6.0 /Od and /O2, Open Watcom 2 and WDK 7.1 amd64; 13 of 13 altered copies caught |
| `scripts/test-aufw.ps1` | `rdcuaufw` 854 checks, 0 failures on the same four; 16 of 16 altered copies caught |
| `scripts/check-midinf.py --self-test` | 52 of 52 altered copies caught; the nine 3.0 lines in each of the five sections, none in the 10.0 sections, and the 3.0 default written once at 1 in each form of both INFs |
| `tests/guests/audio/test_audmodel.py` | the made-up reading passes every row; 9 altered copies each fail the row they bear on |
| `audio_arrival.py check` | 0 failures after the pins were refreshed |
| `scripts/build-aufe.ps1` | x86 and amd64 built, imports within their lists |

## Not read

- A real USB Audio 3.0 device; a device with two configurations; BADD profiles other than the generic I/O profile (the model offers it only); the headset and the headset adapter's extra controls (not made).
- Vista, 7, 8 and 8.1; Windows 2000; ME; a wizard-driven bind on XP; Windows 10's own USB Audio 3.0 driver serving a function (the base's `usbaudio.sys` claimed the models and failed).
- The model and the driver are written from the same facts (WINUSB 1.4-pre's test devices and the specification's BADD tables, record 0017, section 9.10): a reading on them shows the driver works with that reading of the descriptors, not that a device that differs from it will.
