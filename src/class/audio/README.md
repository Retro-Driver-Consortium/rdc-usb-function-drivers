# src/class/audio

The merged audio core (design record 0017, sections 4 and 10; roadmap tasks 7.1, 7.3, 7.4, 7.8 and 7.10): pure modules, C only, no system header, no allocation, but for the stream engine, which runs over the class-driver contract and allocates through it; built from one source for Windows and for DOS. The stream engine is task 7.10's first step, made (`rdcuaues`; record 0043), the core's class table its second, made (`rdcuaucl`; record 0043, section 11), and the PortCls front end its third (`rdcuaud.sys`: `rdcuauwd.cpp`, `rdcuauwg`, `rdcuaufe`; record 0043, section 12), built by `scripts/build-aufe.ps1`; the DOS glue is its later step.

| File | What it is | From |
|---|---|---|
| `rdcuaudd.c`, `.h` | The descriptor model and the USB Audio 2.0 parser | usb-wdm-free `uacdesc` |
| `rdcuaud1.c`, `.h`, `rdcuaum1.c`, `rdcuaufm.c`, `.h` | The USB Audio 1.0 parser, its model and its formats | `uac1desc`, `uac1model`, `uacfmt` |
| `rdcuaudv.c`, `.h` | One way in: the version read from the function, then its parser | Written here |
| `rdcuaud3.c`, `.h` | USB Audio 3.0 and the BADD profiles, written out as 2.0, corrected by record 0017, section 9.10: on by default, `RdcUsbAudioUac3` is the off switch; a BADD function configuration without its IAD is read as the generic profile (record 0090) | Written here; facts of WINUSB 1.4-pre |
| `rdcuaupl.c`, `.h` | Alternates, rates, the queue, the recovery decisions | `uacplan` |
| `rdcuauck.c`, `.h` | Clocks: the walk to a source, the claims, the set sequence, over a request hook | `uacusb.c`'s walk, cut out; the header written here |
| `rdcuauli.h` | What the core runs, as numbers a host can ask for | Written here |
| `rdcuaura.c`, `.h` | Packet cadence and feedback arithmetic | `uacrate` |
| `rdcuauwa.h` | Feedback deadlines | `uacwatch.h` |
| `rdcuauwt.h` | Clock type for feedback deadlines | `uacwatch.h` |
| `rdcuaufb.c`, `.h` | Feedback lost, and feedback in another format (off) | Written here over `rdcuauwa.h` and `rdcuaura` |
| `rdcuauim.c`, `.h` | Implicit feedback: untested, off | Written here |
| `rdcuaucv.c`, `.h` | Type I formats converted to and from 16-bit PCM | `uacconv` |
| `rdcuauct.c`, `.h` | Class control requests, checked before they are built | `uacctl` |
| `rdcuauvo.c`, `.h`, `rdcuaulv.c`, `.h` | Volume and mute: the units, the ranges, the level engine | `uacvol`, `uaclevel` |
| `rdcuauvq.c`, `.h` | Devices whose volume range or scale is not what they say | Written here; facts of WINUSB 1.4-pre |
| `rdcuaucp.c`, `.h` | The capture graph | `uaccap` |
| `rdcuauca.c`, `.h` | The capture writes: source, level, mute | Written here |
| `rdcuaupc.c`, `.h` | The pacing of the control requests | Written here |
| `rdcuauen.c`, `.h` | The sound engine: devices, streams, mixing, rate conversion, capture (record 0017, section 10) | WINUSB 1.4-pre `aeng.c`, `audio.h` |
| `rdcuausy.c`, `rdcuaust.h` | The General MIDI synthesizer and its tables | WINUSB 1.4-pre `synth.c`, `synthtab.h` |
| `rdcuausr.h` | The rate converter's filters | WINUSB 1.4-pre `srctab.h` |
| `rdcuauet.h` | What the engine and the synthesizer take from outside: base types, the shared ring's facts, the host's table | Written here; facts of WINUSB 1.4-pre |
| `rdcuaugl.c`, `.h` | The glue of question 218: a function of the core as one of the engine's devices | Written here; WINUSB's `uaudio.c` the model |
| `rdcuaues.c`, `.h` | The stream engine: one direction of a streaming interface over the contract's lower edge, the queue, the recovery and the pacing of the alternate by the modules above (record 0043; task 7.10, step 1) | Written here by the rules of usb-wdm-free's `uacusb.c`; WINUSB 1.4-pre's growing queue |
| `rdcuaufe.c`, `.h` | The PortCls front end's pure part: the formats offered and the start a format asks, the ranges and the intersection, the stream's ring and its position, a converted format through the ring, the filter graphs, the remove hold's rules (record 0043, section 12; task 7.10, step 3) | Written here after usb-wdm-free's `uacwdm.cpp`, `uacstream.h`, `uactopo.c` and `uacplan.c`'s remove rules |
| `rdcuauwg.c`, `.h` | The PortCls front end's glue: every call into the class table and the WDM host behind one gate, the engine's callbacks into a stream's ring (record 0043, section 12.6) | Written here after the MIDI front end's glue |
| `rdcuauwd.cpp`, `rdcuaud.rc`, `rdcuaud.inf` | The PortCls front end `rdcuaud.sys`: one WaveCyclic and one Topology filter, the adapter's power management, the PnP path with the remove hold of 98 SE and ME, its version resource and installation file (record 0043, section 12) | Written here after usb-wdm-free's `uacwdm.cpp`, `uacstream.h`, `uac2wdm.rc` and `uac2wdm.inf`; the MIDI front end's passive destruction |
| `rdcuaups.h` | PortCls publication order and optional subdevice withdrawal (record 0066) | Written here and shared with the host test |
| `rdcuaucl.c`, `.h` | The core's class table `RdcuAuClass`: a 1.0 or 2.0 function bound at its AudioControl interface, a 3.0 one unless `RdcUsbAudioUac3` is 0, its clocks, the pacing of its requests and one stream engine for each streaming interface, the starts in `uacusb.c`'s order, suspend and resume, a peer's device reset kept apart from its work entries (record 0043, section 11; task 7.10, step 2; record 0050, section 17) | Written here by `uacusb.c`'s start order and class requests |

Every file but `rdcuauck.h`, `rdcuaudv`, `rdcuauli.h`, the six marked "Written here" since (`rdcuaud3`, `rdcuaufb`, `rdcuauim`, `rdcuauvq`, `rdcuauca`, `rdcuaupc`), the engine's two written here (`rdcuauet.h`, `rdcuaugl`), the stream engine (`rdcuaues`, written here), the class table (`rdcuaucl`, written here) and the PortCls front end (`rdcuaufe`, `rdcuauwg`, `rdcuauwd.cpp`, `rdcuaups.h`, `rdcuaud.rc`, `rdcuaud.inf`, written here) is made by `scripts/arrival-audio/audio-ranges.json`, and the engine's and synthesizer's (`rdcuauen`, `rdcuausy`, `rdcuaust.h`, `rdcuausr.h`) by `scripts/arrival-audio/engine-ranges.json`, where a change to one is made; a line of a file so made is never edited here alone. The names (`rdcuau..`, `RdcuUac...`) are a proposal (roadmap question 381). Tests: `scripts/test-audio.ps1`, for the stream engine `scripts/test-aues.ps1`, for the class table `scripts/test-aucore.ps1`, for the front end's pure part `scripts/test-aufe.ps1` and for its glue `scripts/test-aufw.ps1`; readings: `docs/testing/audio-vectors.md`, `docs/testing/audio-engine.md`, `docs/testing/audio-stream-engine.md`, `docs/testing/audio-core-class-table.md` and `docs/testing/audio-front-end.md`. Comments cite sections of usb-wdm-free's audio design, that project's document.
