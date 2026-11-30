# src/class/midi

The MIDI 1.0 core (design record 0020; roadmap task 7.9): USB MIDI 1.0 devices, a byte stream for each cable of each endpoint; and its WDM front end (record 0020, section 7). A draft, as the class-driver contract is; the front end is built, not read yet in a guest.

| File | What it is |
|---|---|
| `rdcumdco.h` | The pure part's interface: the encoder and decoder, the descriptor model, the port map, the port's name |
| `rdcumdpk.c` | The codec |
| `rdcumdds.c` | The descriptor parser, the ports and the names |
| `rdcumden.h` | The engine's interface: the class table `RdcuMdClass` for a host of the contract, and the upward functions for a system's MIDI interface (ports, names, states, write, read, losses) |
| `rdcumden.c` | The engine, over `rdcuclle.h` and `rdcuclsv.h` |
| `rdcumdwg.c`, `rdcumdwg.h` | The WDM front end's glue: every call of the front end into the engine and the WDM host of `src/adapt`, behind one gate; a stream's state change and the engine's `Suspend` and `Resume` on the instance's executor (record 0020, section 7.3) |
| `rdcumdwd.cpp` | The WDM front end: a PortCls adapter, one MIDI filter for each port number, written after usb-wdm-free's `usbmidi.cpp` (C++, question 24) |
| `rdcumidi.rc`, `rdcumidi.inf` | The front end's version resource and installation file, written after `usbmidi.rc` and `usbmidi.inf`. The class line binds a MIDIStreaming interface that is a function of its own; a class-compliant device's audio control and MIDIStreaming interfaces are one function, now `rdcuaud.sys`'s, reached by that driver's class line where the installer stages it and by the manufacturer set's `src/manufacturer/inf/rdcumidm.inf` meanwhile (record 0050, sections 4.3 and 10) |

`rdcumdco.h`, `rdcumdpk.c` and `rdcumdds.c` arrived from usb-wdm-free by `scripts/arrival-midi`, whose range map is where a change to them is made. MIDI 2.0 alternates are passed over (question 357). The front end's image is `rdcumidi.sys`, built by `scripts/build-midi.ps1`; its glue's host test is `tests/host/rdcumdwt.c` (`scripts/test-urbad.ps1`).
