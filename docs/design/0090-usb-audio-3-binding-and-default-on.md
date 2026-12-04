# 0090. USB Audio 3.0 in rdcuaud: the binding, on by default

Status: the maintainers decided to finish USB Audio Class 3.0 in `rdcuaud.sys` for 0.1.3.0 and to label it "UAC 1.0, 2.0 and 3.0" in the installer (maintainers: "finish USB Audio Class 3.0 in rdcuaud for 0.1.3.0, then the installer will label it UAC 1.0, 2.0 and 3.0"). The choices below follow from that decision and from the readings; they are taken under the standing instruction and are not picks of the maintainers.

Builds on record 0050, sections 7 and 17 (the 3.0 parser and the setting), section 18 (the binding) and record 0017, section 9.10. Test record: `docs/testing/audio-uac3-guests.md`.

## 1. What changes

- `rdcuaud.inf` binds a USB Audio 3.0 function wherever it binds a 2.0 one; it and `rdcumidm.inf` (which carries the same install text, and only manufacturer ids as rows) write `RdcUsbAudioUac3` at 1.
- `RdcUsbAudioUac3` defaults to 1 in the class table. The setting stays as the off switch: 0 answers a 3.0 function "not supported", as before.
- The function-table and class-table parsers accept a 3.0 function whose configuration has no IAD (section 4).
- A test rig reads the driver against QEMU's `usb-uacx` models of USB Audio 3.0 (section 6).

What stays: no 3.0 function is bound on Windows 10 except by the hand-picked id; the configuration is not changed by the driver; the headset's side-tone and the headset adapter's insertion controls stay unmade (record 0050, section 17).

## 2. The class lines

A 3.0 function is named in three places (USB Audio 3.0, `bFunctionSubClass` of the IAD and `bInterfaceSubClass` of the AudioControl interface; the BADD specification, profile subclasses 20h to 26h):

| Line | Names |
|---|---|
| `USB\Class_01&SubClass_01&Prot_30` | a full 3.0 function (its IAD's function subclass 01h, and its AudioControl interface) |
| `USB\Class_01&SubClass_20&Prot_30` to `SubClass_26&Prot_30` | a BADD function by its profile: generic I/O 20h, headphone 21h, speaker 22h, microphone 23h, headset 24h, headset adapter 25h, speakerphone 26h |
| `USB\Class_01&SubClass_00&Prot_30` | listed beside 2.0's `SubClass_00&Prot_20`, for a 3.0 IAD with an undefined function subclass |

Each is listed under the string `%Generic3%`, "USB Audio 3.0 device (RDC)" (a draft wording until the maintainers approve it), in `[Models]` (98 SE, ME, 2000), `[Models.NTx86.5.1]` (XP), `[Models.NTamd64]` (XP x64, Server 2003 x64), `[Models.NTx86.6.0]` and `[Models.NTamd64.6.0]` (Vista to 8.1), each naming the install section the 2.0 lines of that section name. `scripts/check-midinf.py` holds the nine lines in each of those five sections, and in no 10.0 section, with altered copies.

## 3. How Windows groups a 3.0 function, and which configuration

The composite parent (`usbccgp.sys`) makes one function of an IAD's interfaces and gives it compatible ids built from the IAD. Observed on Windows XP SP3 over QEMU's BADD model (IAD subclass 20h): hardware ids `USB\Vid_46f4&Pid_0103&MI_00` and `USB\Vid_46f4&Pid_0103&Rev_0100&MI_00`; compatible ids `USB\Class_01&SubClass_20&Prot_30`, `USB\Class_01&SubClass_20` and `USB\Class_01`. Windows' own `wdma_usb.inf` matches the last (`usb\class_01`) at a lower rank than the first, so a staged `rdcuaud.inf` line outranks it where the INF is accepted: on Windows 98 SE the guest's wizard chose `rdcuaud.inf` for the BADD function by `%Generic3%` unprompted (test record). The class lines are all listed because the id Windows forms depends on whether the device's IAD carries subclass 01h or one of 20h to 26h.

Which configuration: `usbccgp.sys` selects the device's first configuration, and this driver does not change configuration (record 0050, section 17). A device that offers a BADD configuration and a 1.0 or 2.0 one is therefore this driver's on the BADD side if that configuration is first, and Windows' own usbaudio driver's or this driver's 1.0/2.0 side otherwise. The model has a single configuration; a two-configuration device was not read.

Not on Windows 10: it carries its own drivers (its own USB Audio 2.0 driver from version 1703, and a USB Audio 3.0 driver from a later build whose presence in this base was not read). The INF follows its rule for 2.0 there (record 0050, section 18.1): `[Models.NTx86.10.0]` and `[Models.NTamd64.10.0]` list the hand-picked id alone, so no class line of this driver can collide with Windows' own on 10. Read on 10 x64 (22H2 base): `usbaudio.sys` claimed the function of both models and failed to start it (problem code 10) until the hand-picked model was installed, and the driver then ran (test record).

## 4. A 3.0 function configuration with no IAD

Windows XP's `usbccgp.sys` (and, read on 10 x64, the same) hands a function driver its own configuration with the IAD removed: the 76-byte BADD configuration (configuration 9, IAD 8, AudioControl 9, two streaming interfaces with alternate 0 and alternate 1 and one endpoint each) reached the driver as 68 bytes. The driver took the profile of a BADD function from the IAD only, so Windows XP answered the attach `RDCUCL_E_PARAM` and the function did not start (start probe: attach status `fffffff9`). Windows 98 SE's parent leaves the IAD in, so the same function started there.

Decision: a function with no IAD whose AudioControl interface (protocol 30h) is followed directly by the next interface, with no class-specific descriptor between, and whose streaming interfaces carry none either, is a BADD function (a full 3.0 function carries a class-specific AudioControl header and class-specific streaming descriptors), and its profile is the generic I/O profile 20h (a profile limits channel counts and gives terminal types; generic accepts every shape the profiles allow). An IAD, where there is one, decides the profile as before. Both the parser (`rdcuaud3.c`, `Scope`) and the function table (`rdcuaufn.c`, `FnAttach`, which also demanded the IAD) take the form. The vectors in `tests/host/rdcuautt.c`, `rdcuauft.c` and `rdcuauv3.c` carry the 68 bytes as the guest gave them.

## 5. On by default

`RdcUsbAudioUac3` is 1 in the class table and in both settings sections of the INFs (`HKR` no-clobber, as the other settings), so a 3.0 function is served unless a user writes 0. This follows the maintainers' decision to finish 3.0 for the release; the readings of the test record are what it rests on.

## 6. The model and the rig

`usb-uacx` kinds `badd` (BADD generic I/O profile, IAD subclass 20h, 48 kHz, playback 48 frames a packet, capture 48 or 49) and `uac3` (a full 3.0 function with feature units, a clock source and a power domain, its cluster descriptors read by the HIGH_CAPABILITY request) are QEMU test models ported from WINUSB 1.4-pre's test devices (record 0017); both were already in the shared model tree (`qemu-rdcmodels`). One addition: the `startmute` property and the per-stream statistics from the `qm-uac` branch are merged on a worktree of that tree (`qm-uac3`), so that the model can start unmuted (the older build starts every feature unit muted, which a Windows 10 mixer does not clear: Windows 10's mixer controls are the audio engine's, not the device's).

The rig is `tests/guests/audio/run_audg.py leg --device badd|uac3`: the audio rig's own legs (98 SE: rdc-usb-windows's EHCI driver; XP: its own `usbehci.sys`; 10 x64: its own `usbehci.sys`, the amd64 package signed with a throwaway test certificate and test signing set on a first start) with the model plugged by QEMU, `audgd.exe` playing, recording and driving the mixer through WinMM, QEMU's `wav` back end keeping what the model was played, and `audmodel.py` judging it: the binding, the mixer controls and their set and read-back, the requests the model logged, the tone's level and frequency in the file of each plug (a muted play must be silent), the recording's peak, and an unplug while a tone plays followed by a replug, a recording and a tone.

## 7. What was not read

- A 3.0 device with two configurations (BADD first, then 1.0/2.0, or the reverse) and a BADD profile other than generic I/O: the model offers one.
- Implicit feedback, a real UAC 3.0 device, Vista, 7, 8 and 8.1, Windows 2000, ME, the side-tone and insertion controls.
- A Windows 10 build with its own USB Audio 3.0 driver: the base read has none that served the models.
- Windows 10's mixer reaching the device's mute and volume: its mixer is the engine's.

## 8. What changes, what stays

Changes: `rdcuaud.inf`, `rdcumidm.inf`, `scripts/check-midinf.py`, `rdcuaucl.c`, `.h`, `rdcuaud3.c`, `.h`, `rdcuaufn.c`, `rdcuclaw.c` (the start probe prints the configuration bytes, probe builds only), host tests and their altered copies, `scripts/arrival-audio/audio-ranges.json` pins, the audio rig (`tests/guests/audio/audgd.c`, `run_audg.py`, `audmodel.py`), `docs/using/audio-driver.md`, `docs/using/release-notes.md`, `docs/testing/audio-uac3-guests.md`. Stays: every other line of the INFs, the 1.0 and 2.0 paths, the installer's component for the 1.0 class line (rdc-usb-windows's). Its label for the audio driver changes to "UAC 1.0, 2.0 and 3.0" after this lands (rdc-usb-windows's installer lane).
