# 0050 - USB MIDI inside the audio driver, USB Audio 3.0 and USB MIDI 2.0 from WINUSB 1.4-pre, on every system of the guest matrix

**Status: Agreed under the maintainers' decision on design records used by shipped code (roadmap, "Decided"). The maintainers approved proceeding, as recorded below, and answered roadmap questions 1162, 1164, 1170 and 1175. Steps 1 to 6 made (sections 15 to 19).** Twenty-seven questions, roadmap 1160 to 1176, step 3's 1210 to 1214 and step 5's 1220 to 1224. Questions 1160, 1161, 1163, 1165 to 1169, 1171 to 1174, 1176, 1210 to 1214 and 1220 to 1224 are put for decision under the maintainers' standing instruction by their recommended option; questions 1162 (what a release stages by default), 1164 (the systems below Windows 98 Second Edition), 1170 (licence) and 1175 (release 1's scope) belonged to the maintainers and are answered by them (sections 4.3, 4.5, 8 and 11). The maintainers' go is given (maintainers: "Can start"): the record is built for release 1, in the order of section 14.

**Roadmap:** task 7.12 (new), with 7.12-R; it amends tasks 7.9 to 7.11 and questions 357 and 1045 as section 1 says.

## Decided

What binds this record, decided before it:

- **USB MIDI is served by this project's own USB audio driver** (the maintainers' decision put as "option 3"): the audio driver takes the whole audio function, its AudioControl, AudioStreaming and MIDIStreaming interfaces, the node Windows makes for the function on 98 Second Edition, ME, 2000 and XP, so a class-compliant MIDI device works without per-device rows and without a speaker being taken from a driver that serves it. The MIDI core of record 0020 is reused inside the audio front end; `rdcumidi.sys` stays for a lone MIDIStreaming interface. WINUSB 1.4-pre's `usbaudio.c`, which holds its MIDI inside its audio code, is the suggestion followed; record 0020, section 4's two MIDI defects do not come with it.
- **USB Audio 3.0 and USB MIDI 2.0 come from WINUSB 1.4-pre** (maintainers: "If WINUSB 1.4 has UAC 3 and MIDI 2.0, we just port from it into function drivers repo."). WINUSB 1.4-pre has both (section 2.2), so they are ported into this repository's audio driver beside USB Audio 1.0 and 2.0 and the MIDI inside it, as arrived code under the arrival rules: provenance by each file's SHA-256, the permitted differences as regions of a range map, the two MIDI 1.0 defects fixed rather than carried, and each arriving file's licence stated. This supersedes question 357's "MIDI 2.0 not scheduled" (section 1).
- **Every operating system of the guest matrix** (maintainers: "Not just those, every OS in the matrix."): the record says, for each system the RDC packages are read on (Windows 95, NT 3.1, 3.50, 3.51 and 4.0, 98 first edition and Second Edition, ME, 2000, XP and XP x64, Vista, 7, 8, 8.1 and 10, x86 and x64 where both exist), how the ported audio and MIDI driver runs there or why the system cannot be covered, and the readings with the real UM-ONE and Sound Blaster X4 cover every system on every controller it supports. WINUSB 1.4 serves DOS to NT itself, and is the guide for the older systems.
- **One audio core** (question 350, maintainers: "One core from the start (Recommended)"): `rdcuaud.sys` over `RdcuAuClass` serves USB Audio 1.0 and 2.0 from one table (record 0043, section 11); its 3.0 parser `rdcuaud3` is written and off (task 7.11; record 0017, section 9.10).
- **Linux-following bodies** (question 353): a body whose comment names the Linux function it follows waits for an exception recorded in `docs/legal-provenance.md`, or is written again from the specification; facts, constants and tables come.
- **The class contract** is changed only by a record of its own (`AGENTS.md`, "How work is done").

### What was read

- **WINUSB 1.4-pre**, the later snapshot the maintainers named for this work, identified by its files' SHA-256 (it has no commit): `src/nt/src/usbaudio.c` (5,016 lines, `8602cc4890096b1f8198ad589657dd03fa4b0c186adab2a9a615e0f440e1aab0`), `src/nt/src/uavnd.h` and `src/core/uavnd.h` (identical, 1,438, `bd9c1f053b82e3725f0b656532699d78e42f4e6ce61eff0b093dacf312200756`), `src/core/uaudio.c` (4,114, `79c6d221237d84b8b2f648a1ea66a021fba8930ef60f23a54d70ad18a9ee8a9c`), `src/core/aeng.c` (1,723, `dfbe87913d521f920bdd16063275f7e5ca937541745db129770865ad487d7297`), `src/nt/src/uaquirk.h` (1,286, `71abb773e1a617914a4ac23ab67756ff82df1161f036d2d5b1efb8b1c2255208`, the hash record 0017 names), `src/buildtools/genuaq.py` (473, `142b0a25fc26f01cfe2d8976223c1652eeb7cb08263da407927899e6c6d3f3c6`), `src/nt/src/ntaudio.c` (76, `bf4dde6e39ad5bb09eac92fe34bf5bf12bad6107e500afcf839dda7861d244a6`), `src/nt/src/winusbaud.h` (168, `c8ddab5580e440c3d09858307b63b1c55ae613c9e8ce512c57772e256e69aa7a`), `src/nt/src/usbcore.c`'s `ChooseConfig` (995-1024) and attach order (860-940), `src/inf/WINUSBA.INF` (49, `ccab03073a58897bc785289987adf519f5c4b3a7fd3e27118a9c91a5792e5dd2`) and `MANUAL-NT.md` (1,474, `8839afeaed961b30f79962c5ce824f849b8fdaf580b1302d8ce9369ba8c33827`), lines 272-324, 421-425 and 1467-1469. `usbaudio.c` is the copy record 0014 hashed (`8602cc48...`, record 0020, section 4), so every line number below is this snapshot's.
- **This repository at dev:** records 0017 (sections 3.6, 3.8, 9.10), 0020, 0031 (section 13), 0043 (sections 11 and 12); `src/class/audio/rdcuaucl.c`, `rdcuauwd.cpp`, `rdcuaud.inf`, `rdcuaud3.c`; `src/class/midi` (`rdcumden.c`, `rdcumdwd.cpp`, `rdcumdwg.c`, `rdcumidi.inf`); `src/adapt/rdcuclwh.h`; `tests/guests/midi`.
- **The unmerged MIDI binding branch** of this repository (the listed-id INF `rdcumidm.inf`, the rig's `umtab` shape) and its findings, as section 3 cites them; the readings of the real UM-ONE and X4 that branch and the real-device rig gave (section 3).
- **rdc-winwdm at dev:** `README.md` (the driver host's PortCls and KS, `WDMWAVE.DLL`, the Windows 95 `PORTCLS.SYS` library), roadmap Phase 5 and task 5.1.
- **The USB Audio 3.0 specification** (Audio Device Class Definition, Release 3.0), section 3.3, and the Basic Audio Functions document, Release 3.0, as record 0017, section 9.10, read them.

Nothing was run for this record.

## 1. What it changes in earlier decisions

- **Question 357** ("MIDI 2.0 not scheduled"; MIDI 2.0 to be written from the specifications with `usbaudio.c` as evidence only) is superseded by the maintainers' decision above: MIDI 2.0 is ported from WINUSB 1.4-pre (section 6). Its first half stands: `usbmidi`'s pure parts stay the MIDI 1.0 base.
- **Question 1045** bound USB Audio 1.0 by a hand-picked id alone on every system. Section 4 adds the AudioControl class line of a 1.0 function on 98 Second Edition to XP x64, staged by the installer; question 1045 is otherwise unchanged.
- **Task 7.11** keeps USB Audio 3.0 and BADD off until read; section 7 turns them on for a 3.0 function the running configuration holds, behind a setting, once the corrections of record 0017, section 9.10 are made.
- **Record 0020, section 7.5:** `rdcumidi.inf` keeps its lone-MIDIStreaming class line; a MIDI device with an AudioControl interface is `rdcuaud.sys`'s.

## 2. What exists

### 2.1 This repository's audio drivers

There is one audio driver for release: `rdcuaud.sys` (record 0043, section 12), the PortCls front end over `RdcuAuClass`, which binds an AudioControl interface of protocol 00h (USB Audio 1.0) or 20h (2.0) and answers 30h (3.0) `RDCUCL_E_NOT_SUPPLIED` (`rdcuaucl.c`; record 0043, section 11.1). It is the "UAC1" and the "UAC2" driver at once: there is no separate driver for either and none is planned (question 350). `rdcuuac1.sys` is usb-wdm-free's `uac1` in the test set, copied and never staged, which leaves the set when `rdcuaud.sys` has played QEMU's `usb-audio` on 98 Second Edition (task 7.5; question 236); it gains nothing here. **USB Audio 3.0:** no driver of its own exists or is planned; the 3.0 parser and BADD (`rdcuaud3.c`, 361 lines, from WINUSB 1.4-pre's facts) are in the one core and off. **USB Audio 4.0** (its document is published) has no plan in this repository and none here. `rdcumidi.sys` (record 0020) is the MIDI 1.0 driver for a MIDIStreaming interface with no AudioControl interface before it.

### 2.2 WINUSB 1.4-pre's audio and MIDI

`MANUAL-NT.md` 272: "USB Audio Class 1.0, 2.0 and 3.0 (UAC3 BADD profiles too)", following Linux's `sound/usb`; 315-324: USB MIDI output with running status and SysEx, input from its audio interface's version 2, Linux `midi.c`'s vendor protocols, every cable a MIDI device of its own, and "USB MIDI 2.0 devices run with Universal MIDI Packets (Linux midi2.c): group terminal blocks, endpoint and function block discovery, the MIDI 1.0 protocol asked for (a MIDI 2.0-only endpoint is converted both ways); every function block is a MIDI device".

- **Binding.** The audio code is part of `winusbnt.sys` and of the 9x core, not a driver of its own. `AudioAttach` (`usbaudio.c` 2327-2421) takes an AudioControl interface, or a lone MIDIStreaming interface (2418), and claims every audio interface of the function: those of the IAD before it (2361-2367) or of the AC header's collection (`InCollection`, 1910), AudioStreaming by `ParseAlt`, MIDIStreaming by `ParseMidi` (2405-2415); one audio function a device (2345). On 2000 and XP the interfaces it serves never become physical device objects (`usbcore.c` 933-937), so Windows' `usbaudio.sys` never sees the function; on 9x the core makes its own devnodes, `WINUSBA.INF` matching `WINUSB\AUDIO10`, `AUDIO20`, `MIDI` and `AUDIO` (lines 19-22) with `mmdevldr.vxd` and its own wave, MIDI and mixer driver. No INF of it names `USB\Class_01`, `wdma_usb.inf` or `usbaudio.sys`: it never competes with Windows' driver for a function, because it is the controller's driver and keeps the function from Windows.
- **How the ports reach programs.** No KS pin and no driver of Windows' audio stack: `ntaudio.c` makes a device whose direct-call table (`winusbaud.h`: `MidiOut`, from version 2 `SetMidiIn` and `MidiIn`) its sound driver uses, each port or function block a MIDI device (`MidiPorts`, 1739-1773).
- **MIDI 1.0** (`usbaudio.c`): `MidiCreate` 1573-1643, `ParseMidi` 1774-1820, output 4295-4548 (`MidiPut` 4419, `UaMidiOut` 4450, `MidiKick` 4315, `MidiDone` 4298), input 4550-4740 (`MidiInPacket` 4579, `MidiInDone` 4651). Both defects of record 0020, section 4 are still in this snapshot: `MidiPut` drops an event when the ring is full and `UaMidiOut` answers success, and `MidiInDone` does not submit a stalled IN again and nothing clears its halt.
- **MIDI 2.0.** `uavnd.h` 1153-1438, headed as following Linux `midi2.c`, `ump.c` and `ump_convert.c`: the packet sizes (`uv_ump_up` 1179, `uv_ump_words` 1193), MIDI 1.0 to UMP (`uv_ump_from_event` 1201), the stream replies of endpoint and function block info (`uv_ump_stream` 1272), UMP back to MIDI 1.0 (`uv_ump_to_midi` 1314), the discovery and protocol constants (1394-1397), the group terminal blocks by GET_DESCRIPTOR 26h (`uv_ump_gtbs` 1401) and the choice of ports (`uv_ump_ports` 1422: active function blocks, else group terminal blocks, else one). `usbaudio.c`: `IsMidi2` 1644, `UmpSend` 1652, `UmpCollect` 1664-1686, `UmpDiscover` 1687-1738 (endpoint discovery, function block discovery for UMP 1.1, the MIDI 1.0 protocol asked when the endpoint has it, otherwise MIDI 2.0 kept and converted), the conversion at `MidiKick` 4350-4367 and `MidiInPacket` 4613-4624.
- **USB Audio 3.0 and BADD** (`usbaudio.c`): BADD by the IAD's subclass 20h-26h with power domain 10 set to D0 (2368-2372), 3.0's domains set to D0 (2393-2402), the BADD mixer (726), the formats from the packet size (1323, 1399-1400), the fixed 48 kHz clock (1005, 1192), feature units 2 and 5 (2254-2255); in `uaudio.c` the same for the 9x core (`probe_ac` 3001-3030). `aeng.c` has nothing of 3.0.
- **The configuration.** `ChooseConfig` (`usbcore.c` 995-1024) leaves configuration index 0 except for a CDC networking device with a vendor configuration. The USB Audio 3.0 specification, section 3.3, has a 3.0 device's first configuration expose a 1.0 or 2.0 function ("if Host software selects the first indexed Device Configuration, it shall expose an Audio Function that is compliant with ADC 1.0 or ADC 2.0"). So WINUSB 1.4-pre runs a compliant 3.0 device as 1.0 or 2.0 and reaches its 3.0 code only on a device whose first configuration is 3.0.
- **Licence lines.** None of `usbaudio.c`, `uavnd.h`, `uaudio.c`, `aeng.c`, `uaquirk.h`, `genuaq.py`, `ntaudio.c` or `winusbaud.h` carries a licence, copyright or SPDX line. `MANUAL-NT.md` 1467-1469 says "GPL-3.0, see LICENSE", and the snapshot holds no `LICENSE` file. The maintainers' statement of WINUSB's licence is "WINUSB license is actually GPL 2.0 or later" (question 215). `uavnd.h` says that everything in it follows the Linux 7.4-rc3 drivers it names, its UMP part `midi2.c`, `ump.c` and `ump_convert.c`; `uaquirk.h` is data taken from Linux's ALSA USB audio driver by `genuaq.py`; `usbaudio.c` and `uaudio.c` say they follow Linux's `sound/usb`. Section 8 puts these facts to the maintainers; this record draws no conclusion from them.

## 3. What the systems do with an audio function

Read by the MIDI binding branch (its record 0020, section 9, unmerged) and by the real-device rig:

- **98 Second Edition, ME and 2000** (the hub's composite parent) **and XP** (`usbccgp.sys`) group an AudioControl interface with the audio-class interfaces after it into one function, `USB\VID_v&PID_p&MI_nn`, whose compatible ids are `USB\Class_01&SubClass_01&Prot_00`, `USB\Class_01&SubClass_01` and `USB\Class_01`. A real MIDI device (the UM-ONE, AudioControl 0 and MIDIStreaming 1) is such a function; `USB\Class_01&SubClass_03` is seen only for a MIDIStreaming interface with no AudioControl interface before it, so `rdcumidi.inf`'s class line never reaches a class-compliant device (finding F1 of the real-device rig, read on 2000 with the UM-ONE).
- **`wdma_usb.inf` binds the bare `USB\Class_01`** on 98 Second Edition, ME, 2000 SP4 and XP SP3. A line on `Class_01&SubClass_01&Prot_00` outranks it on every 1.0 speaker, microphone and headset; no INF line tells a MIDI-only function from an audio one.
- **Windows 2000's own `usbaudio` install froze the guest once** at the plug of the real UM-ONE on UHCI (observation O1 of the real-device rig; the first plug did not freeze). It is evidence against leaving any function to Windows' first-plug install on 2000, not a proof of a defect of Windows.
- **ME's composite parent** answered a SELECT_CONFIGURATION with empty pipe handles in usb-wdm-free's readings, which re-selected the interface; this repository's URB adapter (`src/adapt/rdcuclaw.c`) has no such fallback.
- **The X4** (USB Audio 2.0) ran on Windows 10 with Windows' `usbaudio2.sys` at 480 Mb/s through QEMU's `qemu-xhci`; Windows has no 2.0 driver before 10 version 1703, so `rdcuaud.sys` is the only one on 98 Second Edition to 8.1.

## 4. Which driver binds the function, system by system (questions 1160 to 1164)

### 4.1 One driver gains MIDI (question 1160)

`rdcuaud.sys` gains MIDI for 1.0, 2.0 and 3.0 functions alike, since one table serves all three; `rdcuuac1.sys` does not (a test vehicle, never staged), and no separate driver is made. `rdcumidi.sys` stays, for the lone MIDIStreaming interface only, and the two INFs never name the same id (`check-midinf`'s rule, extended to `rdcuaud.inf`).

### 4.2 How MIDI joins the audio front end (question 1161)

**In the core: one function-level class table.** The WDM host runs one class table on one device (`rdcuclwh.h`; `RdcuClWhStart` selects the configuration once), so two hosts on one function would both select it. The audio core gains a table that is the function's: it attaches `RdcuAuClass` at the AudioControl interface and the MIDI engine (`RdcuMdClass`) at each MIDIStreaming interface the function holds (the IAD's range for 2.0 and 3.0; the AC header's `baInterfaceNr` collection for 1.0, USB Audio 1.0, 4.3.2), and passes each entry (`Work`, `Deferred`, `Suspend`, `Resume`, `Detach`) to both, so record 0031, section 13's one-at-a-time rule holds for both together. The reset entries go to both as well, since the MIDI engine invalidates its pipe handles at `ResetBegin`, reopens them at `ResetRestore` and settles its failures at `ResetEnd` (`rdcumden.c`), and the host calls only its own table's: `ResetBegin` to the audio side, then to each MIDI side; `ResetRestore` to each in the same order, every side tried even after one fails, the table keeping each side's own answer and answering the host success when any side restored, failure only when none did; `ResetEnd` to each side with its own outcome: failure to a side whose restore failed, whatever the host gives (the MIDI engine's `ResetEnd` closes every pipe of its instance and marks it dead on failure, `rdcumden.c`, so only that side settles as failed, its calls answered gone), and to every side that restored the outcome the host gives, which is a failure only when the reset failed for the whole device, ending every side; a reset that meets a `Detach` follows the host's rule for the outer table (record 0043, section 11.5), the table passing the `Detach` to every side whatever the reset reached. Host tests: a reset of a combined function with an audio stream and a MIDI port running, a failed restore of the MIDI side and of the audio side, a function with two MIDIStreaming interfaces whose one fails its restore while the other stays usable, a reset failed for the whole device ending every side, a reset beside a detach. A function with MIDIStreaming interfaces and no AudioStreaming interface (a MIDI-only device) attaches the MIDI side alone. If the table needs anything of the contract that it lacks (an instance made for a second interface of the same function), that is a change of the contract and its own record, made first.

**In the front end: more subdevices of the same adapter.** `rdcuaud.sys` registers, beside its WaveCyclic and Topology filters (none of them for a MIDI-only function), `rdcumidi.sys`'s MIDI filters: one `IMiniportMidi` filter for each port number, as `rdcumdwd.cpp` makes them, the code compiled from the same source into both images and called through `rdcumdwg.c`'s gate, which the audio glue's stop closes with its own. The two front ends treat a surprise removal differently: `rdcuauwd.cpp` shuts the device down and passes the removal to PortCls (record 0043, section 12.7), `rdcumdwd.cpp` stops the engine and does not tell PortCls, since PortCls then fails every later request on the device, a MIDI stream's cleanup and close included, and the remove that follows the last close never comes (observed by usbmidi on Windows 2000; `rdcumdwd.cpp`'s comment at the surprise removal). An adapter holding MIDI filters takes the MIDI rule (question 1176): both gates closed, PortCls not told, wave and MIDI streams answering at the closed gates until the remove, which PortCls sees, with the audio side's remove hold of 98 Second Edition and ME kept; an adapter with no MIDI filter keeps record 0043's rule unchanged. Read by a host test and by a removal with an audio and a MIDI stream open together on 2000, 98 Second Edition and XP. PortCls adapters with wave, topology and MIDI subdevices are the ordinary shape of a sound card driver; a bus inside a PortCls driver making a child for `rdcumidi.sys` would put a PnP bus where PortCls owns the dispatch.

### 4.3 The binding on 98 Second Edition, ME, 2000, XP and XP x64 (question 1162)

`rdcuaud.inf`'s `[Models]` (98 Second Edition, ME, 2000), `[Models.NTx86.5.1]` (XP) and `[Models.NTamd64]` (XP x64 and Server 2003 x64) gain `USB\Class_01&SubClass_01&Prot_00`, and the INF gains `[Models.NTx86.6.0]` and `[Models.NTamd64.6.0]`, which Vista to 8.1 read instead, with 2.0's two class lines and the hand-picked id alone, so the 1.0 line never reaches Vista or later (section 4.4): every 1.0 function (audio only, MIDI only, or both) is `rdcuaud.sys`'s, as the maintainers' decision has it; 2.0's two class lines stay. This puts `rdcuaud.sys` in the place of Windows' own `usbaudio.sys` for every 1.0 speaker, microphone and headset, so the replacement is deliberate and reversible:

- **Staged before the first plug.** The installer (rdc-usb-windows) stages the INF before any audio device is plugged, so 2000's own install (O1) is never reached for a function the INF names. A function Windows has already installed keeps its driver until the installer's update step reinstalls it.
- **Rollback.** The installer's uninstall removes the staged INF and reinstalls every function bound to `rdcuaud.sys`: a function Windows has a driver for (a 1.0 function, by `wdma_usb.inf`) is bound by it again; one it has none for (a 2.0 function before Windows 10) is left with no driver, as before the package; read on each system (section 9).
- **The default** is the maintainers' (what a release stages): (a) the class line staged by default once section 9's readings pass on the four systems, an installer component that leaves it out, and until those readings the component off by default; (b) always opt-in; (c) staged by default from the start. **Answered by the maintainers**, as relayed with the go: the class line is opt-in until section 9's readings pass, that is (a): the installer's component that stages it is off by default until those readings pass on the four systems.

### 4.4 Vista, 7, 8, 8.1 and 10 (question 1163)

Windows' own audio stack owns the function: `usbaudio.sys` serves 1.0 and MIDI 1.0 on every one of them, and `usbaudio2.sys` serves 2.0 from Windows 10 version 1703. A signature does not keep Windows' driver in place: from Windows 7 the policy that ranks every trusted signature alike is on by default, so a signed package's class line would rank on its id match against Windows' own. What keeps Windows' driver is that the INF names no 1.0 class line for these systems: `[Models.NTx86.6.0]` and `[Models.NTamd64.6.0]` (Vista to 8.1) and `[Models.NTx86.10.0]` and `[Models.NTamd64.10.0]` (10) list 2.0's class lines where Windows has no 2.0 driver (Vista to 8.1) and otherwise the hand-picked id alone; `check-midinf` fails an INF that puts the 1.0 line in any decoration Vista or later reads, and a leg on each of these systems plugs a 1.0 device and the UM-ONE with the package staged and reads that Windows' driver is chosen. On x64 the image loads only signed (rdc-usb-windows's signing). So: 2.0's class lines stay where Windows has no 2.0 driver (Vista to 8.1, record 0043, section 12.9); a 1.0 function, a MIDI device and a 2.0 function on 10 are this driver's only when chosen for that device, by the installer's install for a device the user names or by hand (`RDCUAUD_BY_HAND`), and given back by the same step's undo. What it adds there: MIDI 2.0's function blocks and USB Audio 3.0, neither of which Windows 10 serves. Windows 11 is not a system of the matrix.

### 4.5 Windows 95, NT 3.1 to 4.0, and 98 first edition (question 1164)

- **NT 3.1 to 4.0:** the same `rdcuaud.sys` image, hosted by rdc-winwdm's `WDMHOST.SYS` with its own PortCls and KS, as the other class images are; `WDMWAVE.DLL` already makes each render and capture pin of a hosted `Wave` filter a waveOut or waveIn device (rdc-winwdm `README.md`). It has no MIDI side: a hosted MIDI filter reaches no program until `WDMWAVE.DLL` (or a sibling) answers WinMM's MIDI messages over a KS MIDI pin. No INF installs a driver there; rdc-winwdm's `HOSTCTL.EXE` does.
- **Windows 95:** the same image under `WINWDM.386`, with rdc-winwdm's Windows 95 `PORTCLS.SYS` library (its task 5.1, begun). Nothing makes a hosted filter a WinMM device on 95: neither a wave nor a MIDI driver exists there.
- **98 first edition:** this audio and MIDI package is for Windows 98 Second Edition and later; `rdcuaud.sys`'s x86 imports are held to the first edition's list already, so a later release needs no change here.
- **What WINUSB 1.4 does there:** on 9x its own devnodes with `mmdevldr.vxd` and its own wave and MIDI driver; on NT its direct-call device and its sound driver (section 2.2). Its shape, a WinMM driver over a table of calls, is the guide for the missing pieces, which are rdc-winwdm's (the framework stand-ins live there, `AGENTS.md`, "Purpose"): (a) a MIDI side for `WDMWAVE.DLL` on NT and a WinMM wave and MIDI driver over hosted KS filters on 95, rdc-winwdm's, the legs of these systems written now and recorded as not runnable until then; (b) an upper side here calling the core directly, as WINUSB 1.4's sound driver does, which would make a second front end beside the PortCls one; (c) not covered. Recommended: (a). **Answered by the maintainers**, as relayed with the go: (a), and the wave and MIDI driver that brings the hosted filters to programs on Windows 95 and NT 3.1 to 4.0 lives in rdc-winwdm, designed by a record of its own there before its code; with question 1175's answer it is built in release 1, so the legs of these systems are read once it is merged, not recorded as not runnable.

## 5. How the MIDI ports are exposed (question 1165)

As `rdcumidi.sys` exposes them, on every WDM system: KS MIDI pins of PortCls `IMiniportMidi` filters, one filter for each port number; on 98 Second Edition and ME, SysAudio and WDMAUD make each pin an MMSYSTEM MIDI device, as on 2000 to 10. The names are record 0020's (questions 391 and 514). A MIDI 2.0 function block is a port of its own, named by its function block name (section 6). The KS states map to the engine's as record 0020, section 7.3 has them.

## 6. USB MIDI 2.0 from WINUSB 1.4-pre (question 1167)

- **What arrives.** `uavnd.h` 1153-1438 (the UMP part) into a candidate `candidate/winusb-1.4-pre/midi`, by its SHA-256, and by a range map into `src/class/midi` as a module of the core (proposed `rdcumdum.c`, `.h`): the codec, the stream replies, the group terminal blocks and the choice of ports, every permitted difference a region of the map (includes, names, the contract's types). `usbaudio.c`'s `IsMidi2`, `UmpSend`, `UmpCollect` and `UmpDiscover` (1644-1738) and the conversion at 4350-4367 and 4613-4624 are carried by the same map into the MIDI engine (`rdcumden.c`), their `Os*` and `Usb*` calls replaced by the contract's.
- **What does not arrive.** WINUSB 1.4-pre's MIDI 1.0 path (`MidiCreate`, `MidiPut`, `UaMidiOut`, `MidiKick`, `MidiDone`, `MidiInPacket`, `MidiInDone`, `MidiInKick`): the core's own MIDI 1.0 path (record 0020) is the better one (record 0017, section 3.6) and stays, so the two defects of record 0020, section 4 cannot come with the port: the code they live in is not taken, the mutants `w-stalled-in`, `w-stalled-in-halt` and `w-out-ring-drop` stay pinned, and the UMP path runs over the engine's own submission, stall and ring rules (questions 393 and 394), so a stalled UMP IN is cleared and resubmitted and a full UMP ring tells the writer what was taken. Its nine vendor MIDI protocols stay held (record 0017, section 3.6; manufacturer set).
- **How it runs.** A MIDIStreaming interface whose alternate 1 is MIDI 2.0 (USB MIDI 2.0, alternate setting 1): the engine selects it, sends endpoint discovery, function block discovery for UMP 1.1, and asks the MIDI 1.0 protocol when the endpoint offers it, else keeps MIDI 2.0 and converts both ways, as `UmpDiscover` does; every active function block (else group terminal block) is a port. Alternate 0, MIDI 1.0, stays what runs while the setting `RdcUsbMidiUmp` is 0, the default until a model or a device reads alternate 1 (section 9), as task 7.11 keeps 3.0 off; the setting is written by both INFs and documented in `docs/using/midi.md`. `rdcumidi.sys` gets it too (a lone MIDIStreaming interface may be 2.0).
- **For rdc-usb-dos** the module is in the core, so its hosts get it with the core.

## 7. USB Audio 3.0 and BADD (question 1168)

`rdcuaud3` stays the module; it is compared with this snapshot's `usbaudio.c` and `uaudio.c` 3.0 and BADD parts (section 2.2), and what differs comes by the audio range map with its regions. Record 0017, section 9.10's mismatches with the documents are corrected, each with a vector: the entity lengths checked against their forms, `bmFormats` read as eight bytes, BADD's input power domain 11 set with domain 10, the profile's directions and channel counts checked, the profile's terminal types made. `RdcuAuClass` then opens a 3.0 function (protocol 30h) instead of answering `RDCUCL_E_NOT_SUPPLIED`, while `RdcUsbAudioUac3` is 1 (default 0 until read). The configuration is not changed: a compliant 3.0 device runs its first configuration's 1.0 or 2.0 function (section 2.2, the specification's section 3.3), as under WINUSB 1.4-pre, and 3.0 is reached on a device whose running configuration holds it; choosing the 3.0 configuration is a whole-device step for rdc-usb-windows (its SelectConfig item), not taken here. Implicit feedback stays as task 7.11 has it.

## 8. Licence of what arrives (question 1170)

Stated plainly, as section 2.2 found it: no arriving file carries a licence line; WINUSB 1.4-pre's manual says GPL-3.0 and the maintainers' statement says GPL-2.0-or-later (question 215); the UMP code says it follows Linux's `midi2.c`, `ump.c` and `ump_convert.c`, the 3.0 code Linux's `sound/usb`, and `uaquirk.h` is Linux data. This repository's licence is GPL-2.0-or-later (`README.md`, "Licence"). The licence line of each Linux file named, at the version `uavnd.h` names, is to be read and recorded in `docs/legal-provenance.md` before the arrival. Questions for the maintainers: (a) the maintainers' decision to port is taken as question 353's exception for the bodies named in sections 6 and 7, each recorded in `docs/legal-provenance.md` with the Linux file it follows and that file's own licence line, and the GPL-3.0 line of the manual answered by the maintainers' statement of question 215; (b) the bodies written again from the USB MIDI 2.0, MIDI 2.0 UMP and USB Audio 3.0 specifications, WINUSB 1.4-pre's as evidence (question 357's old way), facts and constants coming; (c) the arrival waits until WINUSB 1.4-pre carries licence lines. Recommended: (a), a decision only the maintainers can make. **Answered by the maintainers**, as relayed with the go: what arrives is under GPL-2.0-or-later, as this repository; the licence line of the Linux file each ported body follows, at the version `uavnd.h` names, is recorded beside that file's entry in `docs/legal-provenance.md`; no statement of the author is cited for these files. That is (a) without its last clause: the manual's GPL-3.0 line is stated as a fact of the snapshot and not answered by citing a statement.

## 9. Tests (question 1174)

- **Host suites.** The function table: an audio-only, a MIDI-only (`umtab`: AudioControl 0, MIDIStreaming 1, OUT 02h, IN 81h), a combined (AudioControl 0, AudioStreaming 1, MIDIStreaming 2) and a 2.0 IAD function with MIDIStreaming, each through the glue, the WDM host and the URB adapter (`tests/host/rdcumdwt.c`'s cases extended into the audio front end's test, `scripts/test-aufw.ps1`), the stop with both gates, altered copies of the table and the glue. The UMP module against vectors: the conversions both ways, the stream replies, the ports' choice, a stalled alternate 1 IN, a full UMP ring, a MIDI 2.0-only endpoint; altered copies. The 3.0 corrections each with a vector. The URB adapter's re-select on empty pipe handles (question 1171) with altered copies. Four legs each (MSVC 6.0 `/Od` and `/O2`, Open Watcom 2, WDK 7.1 amd64). Images within both Windows 98 lists and their import lists. The ME fallback and the INF rules in `check-midinf`.
- **The rig, emulated.** `tests/guests/midi`'s `mididev.py --shape umtab`, and new shapes `combo` (AC, AS, MS) and `ump` (a MIDI 2.0 alternate 1), on every system of the matrix on every controller it supports, with QEMU's `usb-audio` for audio-only.
- **Real devices.** The UM-ONE (0582:0168) and the Sound Blaster X4 (041E:3278, USB Audio 2.0, the confirmation that audio still works) passed to the guest by the real-device rig, one job a device at a time under its lock, the X4 never with an isochronous buffer size of 1. Once `rdcuaud.sys` has MIDI, it is the driver the UM-ONE runs in every leg. The legs, as the guest matrix of the RDC packages has its systems and controllers:

| System | Controllers | How it runs | UM-ONE | X4 |
|---|---|---|---|---|
| 95 RTM, OSR2, OSR2.5 | UHCI, OHCI, EHCI, xHCI | `WINWDM.386` (4.5) | through rdc-winwdm's 95 wave and MIDI driver, deferred under question 1343 | the same |
| NT 3.1, 3.50, 3.51, 4.0 | UHCI, OHCI, EHCI, xHCI | `WDMHOST.SYS` (4.5) | through rdc-winwdm's MIDI side for programs, deferred under question 1343 | wave through `WDMWAVE.DLL` |
| 98 first edition | its own UHCI | no binding for this driver in release 1 | not covered | not covered |
| 98 Second Edition, ME | UHCI, OHCI (own), EHCI, xHCI | WDM, class line (4.3) | every controller | EHCI, xHCI (high speed) |
| 2000, XP | UHCI, OHCI (own), EHCI, xHCI | WDM, class line (4.3) | every controller; 2000 staged before the plug | EHCI, xHCI |
| XP x64, Server 2003 x64 | xHCI | WDM, class line, signed | xHCI | xHCI |
| Vista, 7, 8, 8.1 (x86, x64) | xHCI | WDM, chosen per device (4.4) | xHCI, by the installer's per-device step | xHCI, the 2.0 class line |
| 10 (x86, x64) | xHCI | WDM, chosen per device (4.4) | xHCI, per device | xHCI, per device beside `usbaudio2.sys` |

Each leg reads: the function bound to `rdcuaud.sys` (or, on 10 and Vista to 8.1 for 1.0, left to Windows until chosen), a note out and a note in through MMSYSTEM, for the X4 a 5 s recording and a 5 s tone; a standby and resume; a surprise removal with a stream open; the uninstall leaving the function as it was before the package (4.3): the UM-ONE and a 1.0 device bound by Windows' driver again, the X4 with no driver before Windows 10 and with `usbaudio2.sys` on 10. The UM-ONE is a full-speed device, so EHCI legs reach it through the companion or a hub as each system's rig has it; the X4 runs only at high speed.

## 10. `rdcumidm.inf` (question 1166)

The MIDI binding branch's listed-id INF (`src/manufacturer/inf/rdcumidm.inf`, the UM-ONE's `MI_00` row, bound to `rdcumidi.sys`) is the stopgap until section 4.3's class line is staged: (a) merged as it is, its rows moved to `rdcuaud.sys` by the change that gives `rdcuaud.sys` MIDI (a listed MIDI device then gets its audio too), dropped when the class line is staged by default; (b) dropped now; (c) kept for good beside the class line. Recommended: (a): the class line ships only after section 9's readings (4.3), and a listed device should work meanwhile.

## 11. Release 1 and the size of the work (question 1175)

**Recommended for release 1** (what a release contains is the maintainers'): MIDI inside `rdcuaud.sys` with the class line on 98 Second Edition to XP x64 and per device on Vista to 10; MIDI 2.0 and USB Audio 3.0 ported, built, host-tested and off by their settings until read; the legs of 95 and NT 3.1 to 4.0 written and recorded as not runnable until rdc-winwdm's WinMM MIDI and 95 sides exist (task 7.12-R and `docs/testing/untested-release-1.md`). **Answered by the maintainers**, as relayed with the go: release 1, everything of this record built in it, that is (b): the 95 and NT 3.1 to 4.0 sides are built in release 1 by rdc-winwdm's record (question 1164), the installer's part by rdc-usb-windows's, and MIDI 2.0 and USB Audio 3.0 ported and built, still off by their settings until read.

Under roadmap question 1343, the Windows 95 and NT 3.1 to 4.0 portions of the integration and readings move to a later release.

**Size**, counted as lines of C and C++ written or carried, by the sizes of what exists (`rdcuaucl.c` 913, `rdcuauwd.cpp` 994, `rdcumden.c` 1,430, `rdcumdwd.cpp` 519, `rdcuaud3.c` 361) and of what arrives (section 2.2):

| Part | Here |
|---|---|
| The function table, the front end's MIDI subdevices and the shared gate | about 600, tests about 900 |
| `rdcuaud.inf`'s lines, `check-midinf`, `rdcumidm.inf`'s rows moved | about 150 |
| MIDI 2.0: the UMP module (about 290 arriving) and the engine's alternate 1 (about 300) | about 600, tests about 700 |
| USB Audio 3.0: the snapshot's differences and section 9.10's corrections | about 300, tests about 400 |
| The URB adapter's re-select (question 1171) | about 80, tests about 150 |
| The rig's `combo` and `ump` shapes, the per-system legs | about 500 |
| **This repository** | **about 2,200 of driver code and 2,600 of tests and rig** |
| rdc-usb-windows: the installer's component, its per-device step on Vista to 10, the rollback | about 400 (its own record) |
| rdc-winwdm: `WDMWAVE.DLL`'s MIDI side on NT; a WinMM wave and MIDI driver over hosted filters on 95 | about 600 and about 2,000 (its own records) |
| Guest legs | 2 devices by about 70 system and controller cells, the supported release 1 cells under task 7.12-R. Read the hosted Windows 95 and NT 3.1 to 4.0 cells in a later release once rdc-winwdm's part is merged (question 1343) |

## 12. Questions

Each is also a numbered question of `docs/roadmap.md`.

- **1160. Which audio driver gains MIDI** (sections 2.1 and 4.1). (a) `rdcuaud.sys` alone, for 1.0, 2.0 and 3.0 functions, being the one audio driver; `rdcuuac1.sys` not; no separate 2.0 or 3.0 driver; `rdcumidi.sys` for a lone MIDIStreaming interface; (b) `rdcuuac1.sys` too; (c) a new combined driver. **Recommended: (a)**: question 350's one core is one driver, and `rdcuuac1.sys` is never staged.
- **1161. How MIDI joins the audio driver** (section 4.2). (a) A function-level class table in the audio core attaching the audio table and the MIDI engine under one WDM host, and `rdcumidi.sys`'s MIDI filters registered as subdevices of `rdcuaud.sys`'s adapter from the same source, behind its gate; the reset entries passed to every side in a fixed order, each side tried and ended by its own outcome, the host told of a failure only when no side restored; a contract change, if one is needed, by its own record first; (b) `rdcuaud.sys` a bus making a child for `rdcumidi.sys`; (c) WINUSB 1.4-pre's own surface. **Recommended: (a)**: one configuration select, one PnP path, the shape of a sound card adapter; (b) puts a bus where PortCls owns the dispatch.
- **1162. The binding on 98 Second Edition to XP x64, and its default** (section 4.3). The class line `USB\Class_01&SubClass_01&Prot_00` in `rdcuaud.inf`, staged by the installer before the first plug, with a rollback; then (a) staged by default once section 9's readings pass on the four systems, an installer component off by default until then; (b) always opt-in; (c) by default from the start. **Recommended: (a)**. Answered by the maintainers: (a), opt-in until the readings pass (section 4.3).
- **1163. Vista to 10** (section 4.4). (a) Windows' own driver keeps 1.0, MIDI 1.0 and (on 10) 2.0, the INF naming no 1.0 class line in any decoration Vista or later reads (`[Models.NTx86.6.0]` and `[Models.NTamd64.6.0]` added), checked by `check-midinf` and read by a leg; `rdcuaud.sys` by a per-device choice and its undo; 2.0's class lines on Vista to 8.1 as now; (b) class lines everywhere; (c) not offered there. **Recommended: (a)**: from Windows 7 every trusted signature ranks alike, so only the INF's decorations keep Windows' driver in place, and Windows' driver serves those devices.
- **1164. Windows 95, NT 3.1 to 4.0, and 98 first edition** (section 4.5). (a) The same image under `WINWDM.386` and `WDMHOST.SYS`, the WinMM MIDI side on NT and the wave and MIDI side on 95 rdc-winwdm's, legs written and recorded not runnable until then; 98 first edition not installed in release 1; (b) an upper side here calling the core directly, as WINUSB 1.4's sound driver; (c) not covered. **Recommended: (a)**. Answered by the maintainers: (a), rdc-winwdm's side designed by its own record there first and built in release 1 (section 4.5).
- **1165. How the ports are exposed** (section 5). (a) As `rdcumidi.sys`: PortCls MIDI filters, one per port number, MMSYSTEM through WDMAUD on 98 Second Edition and ME, record 0020's names, a function block a port; (b) one filter with every pin; (c) a surface of its own. **Recommended: (a)**: the code exists and is host-tested.
- **1166. `rdcumidm.inf`** (section 10). As section 10. **Recommended: (a)**.
- **1167. USB MIDI 2.0** (section 6). (a) Ported from WINUSB 1.4-pre by a candidate and range map into the MIDI core, only its UMP parts, over the core's MIDI 1.0 engine and its rules, alternate 1 used while `RdcUsbMidiUmp` is 1 (default 0 until read); supersedes question 357's "not scheduled"; (b) the same, on by default; (c) not ported. **Recommended: (a)**: the maintainers' decision ports it; nothing has read it on a device or a model.
- **1168. USB Audio 3.0 and BADD** (section 7). (a) `rdcuaud3` brought to this snapshot and corrected by record 0017, section 9.10, opened by `RdcuAuClass` while `RdcUsbAudioUac3` is 1 (default 0 until read), the configuration not changed; (b) the 3.0 configuration chosen by rdc-usb-windows; (c) left off. **Recommended: (a)**: WINUSB 1.4-pre itself runs the first configuration, which a compliant 3.0 device makes 1.0 or 2.0.
- **1169. The two MIDI 1.0 defects** (section 6). (a) WINUSB 1.4-pre's MIDI 1.0 path not taken, so neither comes; its mutants stay pinned and the UMP path runs on the engine's stall and ring rules; (b) its path taken and the two defects fixed in it; (c) taken as is. **Recommended: (a)**: the core's path is the better one (record 0017, section 3.6).
- **1170. The licence of what arrives** (section 8). As section 8. **Recommended: (a)**. Answered by the maintainers: GPL-2.0-or-later, each ported file's Linux licence line recorded beside it, no statement of the author cited (section 8).
- **1171. ME's empty pipe handles** (section 3). (a) The URB adapter re-selects the interface when SELECT_CONFIGURATION returns a pipe handle of NULL, as usb-wdm-free did, with a host test and altered copies; (b) ME by hand only. **Recommended: (a)**: it knows no device kind, so it is the adapter's.
- **1172. Windows 2000's first plug** (sections 3 and 4.3). (a) The INF staged before the first plug by the installer, `docs/using/` saying so, and a leg plugging the UM-ONE with it staged; (b) nothing more. **Recommended: (a)**.
- **1173. The rollback** (section 4.3). (a) The installer's uninstall removes the INF and reinstalls each function bound to `rdcuaud.sys`, read on each system; (b) the user's Device Manager. **Recommended: (a)**.
- **1174. How it is tested** (section 9). As section 9. **Recommended: as section 9**.
- **1175. Release 1's scope** (section 11). (a) As section 11; (b) 95 and NT 3.1 to 4.0 in release 1 too, waiting for rdc-winwdm; (c) MIDI inside the audio driver only, MIDI 2.0 and 3.0 in release 2. **Recommended: (a)**. Answered by the maintainers: release 1, everything built in it, that is (b) (section 11).
- **1176. A surprise removal in an adapter with MIDI filters** (section 4.2). (a) The MIDI rule for the whole adapter whenever it holds MIDI filters: both gates closed, PortCls not told until the remove, the remove hold of 98 Second Edition and ME kept; an audio-only adapter unchanged; (b) the MIDI rule for every adapter, audio-only included; (c) record 0043's rule, the removal passed to PortCls. **Recommended: (a)**: (c) brings back the Windows 2000 hang `rdcumdwd.cpp` avoids, and (b) changes a front end whose rule has no fault recorded.

## 13. What changes, what stays

Changes, when built: `src/class/audio` (the function table, the front end's subdevices, `rdcuaud.inf`), `src/class/midi` (the UMP module, the engine's alternate 1, `rdcumdwd.cpp` built into both images), `src/adapt/rdcuclaw.c` (question 1171), `candidate/winusb-1.4-pre/midi` and the range maps, `tests/host`, `tests/guests/midi`, `docs/using/midi.md` and `audio-driver.md`, `docs/legal-provenance.md`, the testing records. Stays: the MIDI 1.0 core and its rules, `rdcumidi.sys` for a lone MIDIStreaming interface, the audio core's 1.0 and 2.0 paths, the contract unless section 4.2 needs a record of its own.

## 14. The order of the build

Each step is its own branch, merged once checked, with its host tests on the four legs of section 9 and its own commits; the guest readings of section 9 follow the steps they read.

1. **The function table** (section 4.2): the audio core's function-level table over `RdcuAuClass` and `RdcuMdClass`, the entries and the reset passed to every side, with its host suite; a contract change, if one is needed, by its own record first.
2. **The front end's MIDI subdevices** (sections 4.2 and 5, question 1176): `rdcumdwd.cpp` built into `rdcuaud.sys`, the shared gate, the surprise removal rule of an adapter with MIDI filters, the glue's host test.
3. **The binding** (sections 4.3, 4.4 and 10): `rdcuaud.inf`'s class line and decorations, `check-midinf` over both INFs, `rdcumidm.inf`'s rows moved, `docs/using/`; rdc-usb-windows's installer component, per-device step and rollback by its own record there.
4. **USB MIDI 2.0** (sections 6 and 8): the Linux licence lines recorded in `docs/legal-provenance.md`, the candidate, the UMP module and the engine's alternate 1 behind `RdcUsbMidiUmp`.
5. **USB Audio 3.0 and BADD** (section 7): `rdcuaud3` brought to the snapshot and corrected, opened behind `RdcUsbAudioUac3`.
6. **ME's empty pipe handles** (question 1171): the URB adapter's re-select.
7. **The rig** (section 9): the `combo` and `ump` shapes and the per-system legs.
8. **Windows 95 and NT 3.1 to 4.0** (section 4.5): rdc-winwdm's record and its wave and MIDI driver for programs over hosted filters, in that repository.

## 15. Steps 1 and 2 made

Implementation of sections 4.2 and 5, questions 1160, 1161, 1165 and 1176;
no new design choice is taken. The function table in `rdcuaufn.c` holds
separate audio and MIDI instances over the same host and device. The host
owns their one lock, executor, timer and setting store. Audio keeps indices
0 to 5, including RdcUsbAudioUac3 at index 5 (section 17); the function
settings array holds those six followed by MIDI
settings (none yet). `RDCUAU_FN_SET_MIDI_BASE = RDCUAU_CL_SETTINGS`
reserves the MIDI base. `RdcuMdAttachAt` stores that base and
`RdcuMdConfigGet` adds it to every local MIDI setting index; the standalone
class Attach uses base zero. No setting or contract entry is added.
Work waits in one side can delay another side's Work.

The table follows the AC header collection for USB Audio 1.0 (4.3.2).
For USB Audio 2.0 it uses the parser's collection discovery
(`RdcuUacFunction`), using the IAD range when present (4.6). If XP's
composite parent omits the IAD, discovery starts at the first audio
interface (AudioControl) and includes the contiguous AudioStreaming
interfaces that follow. Only interfaces in the host's set are taken.
It attaches audio only when that collection has AudioStreaming, and MIDI
once per MIDIStreaming interface, in interface-number order. At most
`RDCUAU_FN_MIDI_MAX` (four) MIDIStreaming interfaces are accepted; more
are refused before any child attaches. The side array has one audio slot
and four MIDI slots. PortCls reserves only
`2 + RDCUAU_FN_MIDI_MAX * RDCUMD_MAX_PORTS` subdevice slots. Work returns
PARKED if any side parks, preserving the earliest non-idle deadline.
The reset visits audio then MIDI, tries every restore, keeps each answer and ends
each by its own answer unless the whole reset failed. Audio has no restore
entry: its successful restore is the existing rule of forgetting streams
and letting the next start select them afresh. The host keeps detach out
of a reset as the contract requires. Deferred visits every side; MIDI
re-asks its outstanding deadline on an early run; audio has no Deferred.

The audio glue binds this outer table and routes upward calls to the
child audio instance. Shared MIDI gates use the same host and route their
executor calls to their own child instance. Stop closes those gates and
unbinds notifications before stopping the one host. The MIDI PortCls file
is compiled into both images, with the shared build omitting its own PnP
and host ownership. MIDI filters keep their adapter alive. A MIDI-only
function registers no Wave or Topology. Surprise removal with MIDI closes
both gates and bypasses PortCls until remove; audio-only keeps its existing
rule and the Windows 98 SE and ME remove hold stays in place.

Host cases cover the four-interface bound and refusal above it, mixed
PARKED/PASS_DONE/IDLE results and earliest deadlines, MIDI settings read
through the stored base, and a shared MIDI gate stopped while still open.
The fake work stacks declare only their fiber API imports, with no Windows
header. The amd64 suites use the URB suite's CRT/API include order, then
the DDK include directory. Validation is host tests and the build only;
not read in a guest.

The shared MIDI Device uses the standalone Device's class-local pool
operator delete, so its destructor needs no C runtime. The function suite
uses the audio core suite's Open Watcom flags and allowance for unused
static feedback helpers. A focused combined-function attach case checks
that every MIDI interface produces its own child, then detaches before
streaming cases run; failure stops the suite before a missing child is used.

Validation is recorded in [audio-function-table.md](../testing/audio-function-table.md).

## 16. Step 4 made

### 16.1 Plan before the port

Step 4 carries only the UMP ranges of section 6. The candidate preserves
those lines with CRLF endings. A sibling arrival map places the codec in
rdcumdum.c and rdcumdum.h and the discovery and conversion regions in
rdcumden.c. Contract types replace the source's unsigned-long aliases so
that a UMP word remains 32 bits on every host. No MIDI 1.0 path arrives.
The existing completion, recovery, partial-write and ring rules remain.

RdcUsbMidiUmp is setting index 0 of RdcuMdClass, minimum 0, maximum 1,
default 0. With 1, only alternate 1 with bcdMSC 0200h is selected. Its
bounded descriptors supply the bulk endpoints. Discovery reads group
terminal blocks, then endpoint and function block replies, and requests
MIDI 1.0 when offered. Active function blocks, else group terminal blocks,
else one port covering every group, determine the ports. Discovery uses
instance-owned transfer buffers: a kept transfer retains the instance.
Normal UMP data uses the same IN slots and OUT ring as MIDI 1.0. Output
reserves room for a two-word conversion before consuming a byte.

Checks planned: codec vectors and altered copies, the fake lower edge
bound to the fake host for both settings, discovery and protocol choices,
function block routing, full rings and a stalled IN, the existing MIDI
suites and their three pinned mutants, arrival comparison, both image
architectures and both Windows 98 import lists. Test evidence belongs in
docs/testing/midi-ump.md. Task 7.12 stays open.

The available usbaudio.c has SHA-256
8602cc4890096b1f8198ad589657dd03fa4b0c186adab2a9a615e0f440e1aab0,
the file record 0020 read, rather than section 2.2's snapshot hash. Its
UMP function and conversion line numbers match section 6. uavnd.h has
SHA-256 bd9c1f053b82e3725f0b656532699d78e42f4e6ce61eff0b093dacf312200756.
The Linux version named in its head comment is 7.4-rc3. The own licence
lines of sound/usb/midi2.c, sound/core/ump.c and sound/core/ump_convert.c
at that version are each `// SPDX-License-Identifier: GPL-2.0-or-later`, their line 1.
The arrival's GPL-2.0-or-later is the maintainers' answer to question 1170.
No additional question is needed: sections 6 and 8 decide these choices.

### 16.2 The port and its checks

The candidate has uavnd.h's 286 UMP lines and usbaudio.c's 125 lines in
the three ranges above. ARRIVAL.tsv records each original path and hash,
the source ranges and the candidate hash. ump-ranges.json covers every
candidate line once, with type and prefix renames and pinned replacement
regions. The header wrapper, public prototypes, codec linkage and bounded
GTB advance are explicit edits. Six engine regions adapt IsMidi2, UmpSend,
UmpCollect, UmpDiscover, MidiKick's conversion and MidiInPacket's conversion.
The written support and integration functions are pinned beside them.
ump_arrival.py checks the source hashes, extracted candidate bytes, map
coverage, destination text and support; its self-test alters all eight
destinations and catches them.

The pure module is rdcumdum.c and rdcumdum.h. The alternate-1 parser checks
the entire configuration's boundaries before using a descriptor. It opens
one bulk endpoint each way, or a lone direction, as the arriving path does.
Discovery uses an instance-owned request and buffers, bounded waits and a
synchronous drain before reuse; a refused drain aborts attach, a kept
request retains the instance. The host's store supplies the local setting
index 0.
rdcumidi.sys reads the setting from the device driver key in its front end,
using the names and defaults of RdcuMdClass.Settings, and passes the values
through RdcuMdWgStart to RdcuClWhCreate. The shared MIDI front end does not
read settings: rdcuaud.sys reads them through the function table, whose five
audio rows are followed by RdcUsbMidiUmp. MdSetting uses RdcuMdConfigGet to
translate the child index through its stored settings base.

Every chosen function block keeps one port index, including a block that
has only one direction. RDCUMD_INFO's Ump flag and direction masks let the
gate expose just those directions without compacting the two lists into
different block pairs. MIDI 1.0 retains its count-based shape. Notifications
skip an absent direction and continue to later ports. A reset reopens the
pipes in ResetRestore; ResetEnd, after the device gate lifts but before
Resetting lifts, repeats endpoint and protocol negotiation. Port identities
stay fixed. Without endpoint replies the prior protocol is retained.

rdcumdt2.c adds codec vectors, stream replies, GTB truncations and port
choice, both settings and an out-of-range setting, the two protocol choices,
GTB fallback, multi-group routing, directional function blocks, stalled IN,
a full OUT ring, reset negotiation, a refused discovery drain and a kept
discovery request, over the bound fake lower edge and host. test-midi.ps1
adds this suite, five codec altered copies, and runs the three pinned
WINUSB defect copies against it as well as their existing suites. Its
four compiler legs are MSVC 6.0 /Od and /O2, Open Watcom 2 and WDK 7.1 amd64.
The engine's new link dependency is also in test-urbad.ps1. build-midi.ps1
links the same module into both image architectures. build-aufe.ps1 and
the function-table suites link it alongside rdcumden.c as well.

rdcumidi.inf originally wrote the DWORD default 0 with no-clobber flags
0x00010003 in MidiSupport, shared by its installation sections.
docs/using/midi.md documents the default. At that step, check-midinf
allowed this additional default in the lone-interface INF and checked it
separately, catching changes or removal. The listed-id stopgap was
unchanged. The other piece wrote rdcuaud.inf.

The INF now writes that default through the system-specific settings
sections described in section 18.2.

The Fill altered copies include its MIDI 1.0 loop bound in their fragments,
so the earlier FillUmp loop cannot take the edit. Their original port and
pipe checks remain unchanged. One MdSetting helper reads a MIDI setting
by its own index through RdcuMdConfigGet, applying the stored settings base
for a child of the combined function.

The checks, host suites on four compiler legs with their altered copies, and both images' builds are recorded in docs/testing/midi-ump.md: host tests and the build only; not read in a guest. No new question is taken; sections 6 and 8 decide the choices.

## 17. Step 5 made: USB Audio 3.0 and BADD

`rdcuaud3` is brought to this snapshot and corrected by record 0017, section 9.10, and `RdcuAuClass` opens a protocol 30h function through it while `RdcUsbAudioUac3` is 1 (default 0 at this step, off until a device or a model had read it; record 0090 reads it on a model and makes the default 1). The configuration is not changed, and implicit feedback stays off as task 7.11 has it (section 7; questions 1168 and 1220 to 1224).

**What was read.** The snapshot's `usbaudio.c` (SHA-256 `8602cc4890096b1f8198ad589657dd03fa4b0c186adab2a9a615e0f440e1aab0`): BADD by the IAD's subclass 20h-26h with domain 10 to D0 (2368-2372), the 3.0 domains to D0 (2393-2402), the BADD mixer (726), the formats from the packet size (1323, 1399-1400), the fixed 48 kHz clock (1005, 1192) and the feature units 2 and 5 (2254-2255); and `uaudio.c` (SHA-256 `79c6d221237d84b8b2f648a1ea66a021fba8930ef60f23a54d70ad18a9ee8a9c`), `probe_ac` (3001-3028), the 9x core's same. `rdcuaud3` holds no function body of either: it is written over the facts of this snapshot and of `dev-uacx.c`, corrected against the documents as record 0017, section 9.10 read them.

**The comparison map.** `scripts/arrival-audio/audio-ranges.json` records the snapshot files and their raw SHA-256 values, each fact range and its difference from this core, and contiguous regions of the authored module and its vectors, each pinned by SHA-1. The arrival check compares these regions and, when the snapshot is named, the source files and fact ranges too. These are facts only: no snapshot body is reproduced. The source ranges cover the mixer, fixed clock, packet sizes, feature units, profile selection and power domains; the regions name the correction or preserved behaviour they implement.

**Storage and verification.** Attach retains the translated descriptors until detach, including every failure cleanup, because `UAC_DESC.Bytes` points into them. The class-table vectors check that this storage remains allocated and that a terminal read uses it after Attach. The format vectors confirm that a defined format the translation cannot carry leaves its alternate out and that the reserved high bits are dropped; the BADD power vector sends D0 to both domains, in order, and the class-table start sets them before the stream. Existing limits and opaque units remain as section 9.10 of record 0017 describes: side tone, insertion controls, domain membership and recovery timing are not added here.

**The corrections, each with its vector** (`tests/host/rdcuauv3.c`):

- **The entity lengths are checked against their forms** (4.5): Clock Source 12, Clock Selector 11+p, Clock Multiplier 11, audio Selector 11+p, Mixer 13+p (its channels a cluster's, not read), Sampling Rate Converter 9, Effect 17+4 channels, Processing 9+p, Extension 15+p, Power Domain 11+p; the feature unit's channels stay from its length. A descriptor shorter than its form refuses the function. Vector: each entity one byte short of its form refused, the full form taken.
- **`bmFormats` is read as its eight bytes** (4.7.2, Table 4-49; the format bits of Table A-2): D0 PCM to D4 mu-law carried as they are, D6 (raw data) moved to the 2.0 form's D31 (TYPE_I_RAW_DATA); D5 DSD, D7-D31 the other formats and D32 MPEG-4 AAC ELD are defined but not carried, so an alternate that names one is left out, not read as PCM; only D33-D63 are reserved and dropped. Vectors: a capture alternate naming PCM and raw data keeps `Formats` D0 and D31, read with no encoding; one naming a defined format the translation cannot carry is left out; the reserved bits in the four high bytes are dropped.
- **BADD's input power domain 11 is set with domain 10** (5.3; Tables 6-17 and 6-18): `Badd` lists 10 and, when the profile has a capture path, 11, each set to D0 by `RdcuUac3Power`, which the table calls before the clock and the stream, a device that does not answer failing the start. Vector: a two-direction profile lists both, a one-direction one 10 alone, and a class-table start sets both before the stream.
- **The profile's directions and channel counts are checked** (8.1 to 8.7, Tables 8-27 to 8-33): the widest channels of each direction present are held against the profile, and a function that is not its profile's shape is refused. Vectors: each profile's valid shape opened; a headphone with a capture endpoint, a microphone with playback, a headset with stereo capture, a headset adapter with mono playback and a speakerphone with stereo playback each refused.
- **The profile's terminal types are made** (5.1 to 5.3, Tables 8-27 to 8-33): generic IT4 0200h and OT3 0300h, headphone OT3 0302h, speaker OT3 0301h, microphone IT4 0201h, headset and headset adapter IT4 and OT3 0402h with `bAssocTerminal` 3 and 4, speakerphone IT4 and OT3 0403h with `bAssocTerminal` 3 and 4. The headset's side-tone Feature Unit 7 and Mixer Unit 8, and the headset adapter's insertion controls, connectors and status endpoint, are not made (question 1224). Vectors: each profile's jack and the headset and speakerphone pairs' `bAssocTerminal`.

**The setting.** `RdcuAuClass` gains a sixth setting, `RdcUsbAudioUac3` (index 5, default 0). While 1, `Attach` opens a protocol 30h function through `RdcuUac3Open` (its cluster descriptors asked through the device, at most 32, each once) and answers `RDCUCL_E_TIMEOUT` for a device that does not answer, `RDCUCL_E_GONE` for one that left and `RDCUCL_E_CANCELLED` for a cancelled request; while 0 the answer is `RDCUCL_E_NOT_SUPPLIED`, unchanged. Nothing else of the table changes, and nothing is asked of a 1.0 or 2.0 function that was not. The setting is documented in `docs/using/audio-driver.md` as off by default; the INF does not write it yet (the binding piece does).

**Tests.** `tests/host/rdcuauv3.c` carries the vectors above, and `tests/host/rdcuautt.c` carries the setting: a real 3.0 function and a BADD function each answered `RDCUCL_E_NOT_SUPPLIED` while the setting is 0 and opened while it is 1, the 3.0 function's two clusters asked and the BADD's rate listed with nothing asked; the altered copies of `scripts/audio-mutants.ps1` and of `scripts/test-aucore.ps1`; the counts and builds are recorded in `docs/testing/audio-uac3.md`.

### Questions

Each is also a numbered question of `docs/roadmap.md`, decided under the maintainers' standing instruction (the wording of section 12).

- **1220. How the 3.0 entity lengths are checked** (record 0017, section 9.10). A mixer's channels are a cluster's and a processing unit's process-specific controls are not read. (a) Each fixed part checked against its form, the effect unit's and the feature unit's channels derived from the length, the mixer's and the processing unit's variable controls not counted; (b) the counts read too; (c) refuse every unit not of its exact length. **Recommended: (a)**.
- **1221. How the 3.0 `bmFormats` maps into the 2.0 form** (record 0017, section 9.10). (a) Read as its eight bytes, D0 to D4 carried as they are and D6 (raw data) moved to D31, an alternate naming D5 DSD, D7-D31 or D32 AAC-ELD left out since the translation cannot carry them, and only D33-D63 dropped as reserved; (b) the low four bytes only; (c) raw data carried as a runnable format. **Recommended: (a)**.
- **1222. BADD's power domains** (record 0017, section 9.10). (a) Domain 10 as before and domain 11 added with it when the profile has a capture path, each set to D0 by `RdcuUac3Power`, which the table calls before the clock and the stream; (b) each domain only for the direction it holds; (c) 10 alone, the capture stream's domain left unset. **Recommended: (a)**.
- **1223. A BADD profile whose directions or channel counts are not its own** (record 0017, section 9.10). (a) The function is refused, a device adhering to exactly one profile; (b) the offending direction left out, the rest standing; (c) accepted. **Recommended: (a)**.
- **1224. The profile's terminals, and what is made with them** (record 0017, section 9.10). (a) The profile-specific terminal types and the headset and speakerphone pairs' `bAssocTerminal` now; the headset's side-tone Feature Unit 7 and Mixer Unit 8, and the headset adapter's insertion controls, connectors and status endpoint, a later step; (b) everything now; (c) the terminal types left to the later step too. **Recommended: (a)**.

## 18. Step 3 made: the binding

Sections 4.3, 4.4 and 10, on step 3's own branch. The installer's component, per-device step and rollback of sections 4.3 and 4.4 are rdc-usb-windows's, by its own record there, and are not this repository's.

### 18.1 The class line and the decorations (sections 4.3 and 4.4)

`rdcuaud.inf` gains the AudioControl class line of a 1.0 function, `USB\Class_01&SubClass_01&Prot_00`, in `[Models]` (98 SE, ME and 2000), `[Models.NTx86.5.1]` (XP) and `[Models.NTamd64]` (XP x64 and Server 2003 x64), beside 2.0's two class lines and the hand-picked id. It gains `[Models.NTx86.6.0]` and `[Models.NTamd64.6.0]`, which Vista to 8.1 read instead of the 5.1 and amd64 sections, with 2.0's two class lines and the hand-picked id alone, so the 1.0 line reaches no system Vista or later; `[Models.NTx86.10.0]` and `[Models.NTamd64.10.0]` keep the hand-picked id alone. The `[Manufacturer]` line names the two new decorations. The 1.0 line is staged only while rdc-usb-windows's installer component for it is on, opt-in until section 9's readings pass (section 4.3): the INF holds the line, and the installer decides whether it reaches a system, as record 0043, section 12.9's rule keeps the staging decision the installer's. A new string `Generic10`, drafted "USB Audio 1.0 device (RDC)", names the 1.0 line (question 1211). The two 6.0 decorations name the install sections the 2.0 lines already name on those architectures, `RDCUAUDXP` on x86 and `RDCUAUD` on amd64, so Vista to 8.1 install as XP does (ks.inf and wdmaudio.inf, no restart) (question 1213).

### 18.2 `check-midinf` over the three INFs (sections 4.1 and 4.4)

`scripts/check-midinf.py` now reads `rdcumidi.inf`, `rdcuaud.inf` and `rdcumidm.inf` (question 1212). The MIDI INF keeps its rules as they were: no audio-wide id in any of its model sections (it must not take a speaker), its class line and hand-picked id in `[Models]`, the hand-picked id alone in its decorated sections. `rdcuaud.inf` is held to its exact rows: the 1.0 line in `[Models]`, `[Models.NTx86.5.1]` and `[Models.NTamd64]` and in no later decoration (the 6.0 and 10.0 sections are held row for row, so a 1.0 line there is caught), 2.0's two lines through the 6.0 decorations, the hand-picked id everywhere. No hardware id is named by two of the three INFs. `rdcumidm.inf` is held to `rdcuaud.inf` as it was to `rdcumidi.inf`.

The three INFs write the no-clobber zero default for `RdcUsbMidiUmp` once per system form. Windows 98 SE and ME use `[Settings9x]` with `0x00000003,00,00,00,00` because their Setup does not recognize the NT DWORD flag. The NT installs use `[SettingsNT]` with `0x00010003,0`. Each install's `AddReg` names its settings section, and `rdcumidm.inf` keeps the same install text as `rdcuaud.inf`. The check holds the defaults and references to these forms, with altered copies for wrong or missing entries and references. The audio function table reads the setting when the device starts. MIDI 2.0 stays off by default until alternate 1 is read on a model or device (section 6). `docs/using/audio-driver.md` documents the setting and its default.

### 18.3 The rows moved (section 10)

`src/manufacturer/inf/rdcumidm.inf` is kept under its own name and repointed (question 1210): its one row, the UM-ONE's function `USB\VID_0582&PID_0168&MI_00`, is bound to RDCUAUD, so a listed MIDI device gets its audio, in the undecorated `[Models]` alone (98 SE, ME and 2000), the decorated sections empty (question 1214); its install sections and strings are `rdcuaud.inf`'s, the class INF less its model strings, the row's name kept. `scripts/build-aufe.ps1` copies it beside the x86 image, as `build-midi.ps1` copied it beside the MIDI image, and `build-midi.ps1` no longer does. It is dropped when the class line is staged by default (question 1166).

### 18.4 The user documents

`docs/using/audio-driver.md` says which devices the driver binds system by system: 1.0's class line on 98 SE, ME, 2000, XP and XP x64, staged opt-in by the installer until section 9's readings pass, with the rollback of section 4.3; 2.0's class lines on 98 SE to 8.1; the hand-picked id on 10 and for a 1.0 device on Vista to 10. `docs/using/midi.md` says a class-compliant MIDI device with an audio control interface is `rdcuaud.sys`'s now, by the class line where it is staged and by `rdcumidm.inf`'s row meanwhile, `rdcumidi.sys` staying for a lone MIDIStreaming interface.

### 18.5 Questions

Each is also a numbered question of `docs/roadmap.md`. Decided under the maintainers' standing instruction (maintainers: "If agent raises a question or you need to make a decision, you may take the recommended option and consult [an independent review] with it."; the words in brackets stand for the reviewing tool the instruction names, which this repository does not name): the recommended option taken, not a pick of the maintainers.

- **1210. Where `rdcumidm.inf`'s rows move to** (section 10; question 1166's step). (a) A new manufacturer INF `src/manufacturer/inf/rdcuaudm.inf`, the moved rows bound to RDCUAUD, its install sections and strings `rdcuaud.inf`'s, `rdcumidm.inf` dropped; (b) the rows in `rdcuaud.inf`'s `[Models]` directly, `rdcumidm.inf` dropped; (c) `rdcumidm.inf` kept under its own name, its rows bound to RDCUAUD and its sections `rdcuaud.inf`'s. **Recommended: (c)**: question 1166's "merged as it is" keeps the file, and its name describes the devices it lists, MIDI devices, not the driver that serves them now; (b) breaks question 83 and question 1045, and (a) renames a file whose name still fits. Decided: (c).
- **1211. The 1.0 class line's string** (section 4.3). (a) A new key `%Generic10%` for `USB\Class_01&SubClass_01&Prot_00`, drafted "USB Audio 1.0 device (RDC)", `%Generic%` ("USB Audio 2.0 device (RDC)") and `%Manual%` kept; `check-midinf` knows `Generic10` as the 1.0 line's key; (b) `%Generic%` for both 1.0 and 2.0 lines, one string "USB Audio device (RDC)"; (c) a key for each of the three class lines. **Recommended: (a)**: the wizard must tell a 1.0 device from a 2.0 one, the 2.0 key is already in the tree and nothing needs it renamed, and one key a line is all `check-midinf` needs. Decided: (a).
- **1212. `check-midinf` over the three INFs** (sections 4.1 and 4.4). (a) One script reads `rdcumidi.inf`, `rdcuaud.inf` and `rdcumidm.inf`; the MIDI INF keeps its rules as they are, `rdcuaud.inf` is held to its exact rows (the 1.0 line in `[Models]`, `[Models.NTx86.5.1]` and `[Models.NTamd64]` and in no later decoration, the 2.0 lines through the 6.0 decorations, the hand-picked id everywhere), `rdcumidm.inf` is held to `rdcuaud.inf` as it was to `rdcumidi.inf`, and no hardware id is named by two of the three; (b) a new `check-audinf.py` for the audio INFs, `check-midinf.py` left to the MIDI INF; (c) `check-midinf.py` left to the MIDI INF and `rdcuaud.inf` unchecked. **Recommended: (a)**: the two class INFs never naming the same id is one rule across one script (section 4.1), and the maker-INF-held-to-its-class-INF pattern is already there. Decided: (a).
- **1213. The 6.0 decorations' install sections** (section 4.3). (a) `[Models.NTx86.6.0]` names `RDCUAUDXP` and `[Models.NTamd64.6.0]` names `RDCUAUD`, the same install sections the 2.0 lines already name on those architectures, so Vista to 8.1 install as XP does (ks.inf and wdmaudio.inf, no restart); (b) new sections of their own for Vista to 8.1. **Recommended: (a)**: the install is the same, and a second section per decoration doubles what `check-midinf` holds for no difference. Decided: (a).
- **1214. The moved row's systems** (section 10). (a) The moved row stays in the undecorated `[Models]` alone (98 SE, ME and 2000), the decorated sections empty, as `rdcumidm.inf` had it: on XP and later Windows' own `usbaudio.sys` serves a class-compliant MIDI device, and the class line, once staged, reaches it; (b) the row also in `[Models.NTx86.5.1]` and `[Models.NTamd64]`, now that the class line reaches XP; (c) the row in every decoration. **Recommended: (a)**: the stopgap is for the systems where Windows' own install misbehaves (section 3), and extending a listed id to XP takes the device from a driver that serves it there. Decided: (a).

### 18.6 How step 3 is checked

`scripts/check-midinf.py --self-test` over the three INFs with altered copies (a step of `build.ps1`); the image builds `build-midi.ps1` and `build-aufe.ps1` with their import checks (the latter copies `rdcumidm.inf` beside the x86 image); `check-text` and `check-lists`. The readings: `docs/testing/audio-binding.md` (host checks and the builds only; not read in a guest).

### 18.7 What changes, what stays

Changes: `rdcuaud.inf`; `scripts/check-midinf.py`; `src/manufacturer/inf/rdcumidm.inf` repointed to `rdcuaud.sys`; `scripts/build-aufe.ps1` and `build-midi.ps1`; the READMEs of `src/manufacturer`, `src/manufacturer/inf`, `src/class/midi` and `scripts`, `build.ps1`'s check line, `rdcumidi.inf`'s comment and `AGENTS.md`'s status line; `docs/using/audio-driver.md`, `docs/using/midi.md` and `docs/using/README.md`; `tests/guests/midi/README.md` (the note that `rdcumidm.inf` now binds `rdcuaud.sys`; the rig's rebinding of the `umtab` shape to `rdcuaud.sys` and its driver-name checks are step 7's); the test record `docs/testing/audio-binding.md`. Stays: every other line of the two INFs' installs, `rdcumidi.sys` and its class line for a lone MIDIStreaming interface, the installer's component (rdc-usb-windows's), the rig's driver-name checks until step 7.

## 19. Step 6: ME's empty pipe handles (question 1171)

Made by the URB adapter before this step: when the answer to SELECT_CONFIGURATION leaves an interface with no pipe handle, `src/adapt/rdcuclaw.c` selects that interface again at alternate 0 (`AwUnfilled` and `AwSelectAlt`, after the configuration select), as the framework of Windows does for a composite parent that fills only the first interface of a group. Its host cases are the fake bus's first-only answer in `tests/host/rdcuclwx.c` and the `umtab` and audio-control shapes in `tests/host/rdcumdwt.c`; `scripts/test-urbad.ps1` runs them; an altered copy that never selects an unfilled interface again is not caught by the kernel part's suite (`rdcuclwx.c`) but is caught by the MIDI glue test (`rdcumdwt.c`), whose first-only shapes assert the re-select, so it is kept there. Nothing of this record's other steps changes it. Not read on Windows ME.

## 20. Step 7 made: the rig

Step 7 implements section 9 in `tests/guests/midi`; the existing lone and
captured umtab descriptors remain. Combo presents AudioControl 0, PCM
AudioStreaming 1 (idle alternate 0, stereo 16-bit 48 kHz playback on
alternate 1, isochronous OUT 03h) and MIDIStreaming 2, one cable each way.
Its AC collection includes both streaming interfaces. This rig exercises
MIDI; it does not measure audio samples or claim an audio reading.

Ump is a lone MIDIStreaming interface, MIDI 1.0 at alternate 0 and USB
MIDI 2.0 at alternate 1. GET_DESCRIPTOR 26h returns one bidirectional group
terminal block (group 0, MIDI 2.0). UMP discovery reports version 1.1,
one static active function block named Rig (RDC), MIDI 2.0 only, with
no JR timestamps. Non-stream messages loop back, including SysEx7; its
MIDI bytes drive the existing STOP and power boundaries. USB words are
little endian. Descriptor forms: USB MIDI 2.0 sections 3.1.1, 3.2.2,
5.2 to 5.4 and 6; stream messages: M2-104-UM v1.1.1 section 7.1.
PCM forms: USB Audio 1.0 sections 4.3.2, 4.5 and 4.6, Type I format.
The descriptors and replies are authored fixtures, no source arrival.

The shape selects the package, batch-file driver and checker expectation:
umtab and combo use rdcuaud.sys; lone and ump use rdcumidi.sys. Umtab
keeps rdcumidm.inf beside rdcuaud.inf (section 18). ME joins the 9x leg.
Definitions list 98 SE, ME, 2000 and XP on UHCI, OHCI, EHCI and EHCI
with companions, for every emulated shape; XP x64's existing leg stays.
Full-speed shapes use companions on an EHCI reading. The current rig has
no xHCI leg. The 95 RTM/OSR2/OSR2.5 and NT 3.1/3.50/3.51/4.0 definitions
name their hosts and the section 9 controllers, but are not runnable until
rdc-winwdm's wave and MIDI driver for programs is merged (section 4.5).
Listing definitions starts no guest and supplies no installed base.

For ump, phase 2 provisions the device at alternate 0, then the guest
helper writes and reads back DWORD RdcUsbMidiUmp=1 in its driver key.
Phase 3's cold plug therefore starts with that setting already present;
a failed write prevents that phase. The checker requires the setting line,
alternate 1, the GTB read and endpoint/function-block discovery in the
reading's model trace. The first provisioning plug is not a UMP reading.

No leg or guest was run, and `midigd.exe` is not rebuilt here (the final round builds it); the rig's Python suites were run on the build host, their counts in `docs/testing/midi-rig-shapes.md`. Task 7.12 and
its reading task remain open; no defaults are enabled by these fixtures.

## How its counts were taken

Line counts by `wc -l` and hashes by `sha256sum` of the files named in "What was read"; line numbers by a search of each file. The size estimates of section 11 are estimates, set against the line counts of the existing files named there.
