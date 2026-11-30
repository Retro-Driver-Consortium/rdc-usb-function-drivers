# A real MIDI device's function not reached by the class line

**State:** historical first readings below; F1 is covered by the existing FD manufacturer binding and protected by record 0059; F5 remains unresolved. The installation files and the rig have host checks; the readings of record 0020, section 9.5, to follow (roadmap task 7.9-R). Reported by a reading of a real device passed by QEMU's `usb-host` to Windows 2000 (record 0017, section 5.1's rules), an emulator machine with a real device; a single reading.

**What was observed:** a Roland UM-ONE mk2 in its class-compliant mode, 0582:0168, whose descriptors are the captured set `umtab` (`docs/testing/umone-passthrough.md`), plugged into Windows 2000 under Windows' own UHCI driver, `rdcumidi.inf` staged before the plug. The device was enumerated at full speed; no present device node carried `USB\Class_01&SubClass_03&Prot_00`, the INF's class line, in the 300 s the rig waited, and the rig's guest program reported the class line's device absent. Windows' composite parent made one function of the device's interfaces 0 and 1, `USB\VID_0582&PID_0168&MI_00`, with the compatible ids of interface 0, the audio control interface (`USB\Class_01&SubClass_01`); `wdma_usb.inf`'s `USB\CLASS_01` gave it Windows' own `usbaudio.sys`.

A second reading, the same device on the same system, gave that function `rdcumidi.inf`'s model by hand once the class line had been shown absent; the guest stopped at the plug during Windows 2000's own install of `usbaudio.sys` for the function ("Found New Hardware", "USB Audio Device"; the taskbar clock still at the plug's minute 22 minutes later, QEMU running, no libusb line but the ignored one). The first plug, in the first reading, did not stop the guest. `rdcumidi.sys` was not reached in either of those first two readings. Later inherited observations below did reach its installed service.

**The cause here:** the class line was written for a MIDIStreaming interface alone, the shape of the rig's model (`tests/guests/midi/mididev.py`), which no class-compliant device presents: a USB MIDI 1.0 function has an audio control interface before its MIDIStreaming interface, and the observed Windows 2000/XP composite parents name the function by it (record 0059). Enumeration on 98 SE/ME is unmeasured. The model's shape is why the emulator readings could not show it. The stop of the second reading is in Windows 2000's own audio driver, not in a file of this repository; usb-wdm-free saw the same driver stop 2000 with an emulated device of this shape.

**The earlier fix:** record 0020, section 9 (questions 1150 to 1153), before record 0050 moved the manufacturer package to rdcuaud.sys. No class line names the audio control subclass, which every USB speaker's function carries. A class-compliant device reaches `rdcumidi.sys` by its function's own id from the manufacturer set's `src/manufacturer/inf/rdcumidm.inf`, the UM-ONE mk2's `USB\VID_0582&PID_0168&MI_00` its first row, for 98 SE, ME and 2000; any other is installed by hand on 98 SE and ME, and on 2000 named before its first plug, its id added to that file and the file staged. The driver already took the function's MIDIStreaming interface by its class, whatever its number; host tests now read that over the `umtab` configuration and an audio function (`tests/host/rdcumdwt.c`). The rig's model has a second shape, `umtab`, the captured set's bytes (`docs/testing/midi-front-end.md`, "A real device's function").

**The earlier reading plan:** the readings of record 0020, section 9.5: the `umtab` shape on 2000 and 98 SE, and the real device on 2000, each the function bound to `rdcumidi.sys` from `rdcumidm.inf` with no install of `usbaudio.sys` before it.

## Current FD binding and inherited F5 evidence

Record [0059](../design/0059-midi-composite-binding.md), question 1310:
FD already lists USB\VID_0582&PID_0168&MI_00 in rdcumidm.inf. Its
installation body is now rdcuaud.inf's, installing rdcuaud.sys under
record 0050; build-aufe.ps1 stages it beside that image. The standalone
MIDI INF keeps its 01/03/00 class line and manual-only decorated models.

The retired class repository's final F1 inspection records Windows
2000/OHCI and XP/UHCI trees with AC0+MS1 grouped as MI_00, no MI_01
child, and no 01/03/00 search match. Installing rdcumidi.sys by hand on
MI_00 leaves problem 10 and started=0 after reboot, with the service
loaded. That is unresolved F5, not evidence that the PDO returned only
AC0. The failing NTSTATUS, returned configuration, select results and
PortCls registration need a guest trace. The host cases exercise full
AC0+MS1 and AC-only answers without claiming to reproduce Windows' bus.
98 SE/ME enumeration remains unmeasured. No new guest run is claimed.

The stop of the second reading above, Windows 2000's own install of
usbaudio.sys at the function's first plug, has recurred on later
readings of the same device on 2000 under UHCI and OHCI, with
rdcumidi.sys staged by its class line only: QEMU ended seconds after
each plug and the captures show the enumeration alone. No install by
hand can follow that first plug on 2000. The rig's real-device leg on
2000 therefore takes the umtab package whatever --standalone says:
rdcumidm.inf alone is staged before the first plug (record 0020,
section 9.2, question 1150), rdcuaud.inf kept out of the INF folder so
its class line cannot match the function's compatible id, the plug binds the function by
USB\VID_0582&PID_0168&MI_00 to rdcuaud.sys, no install by hand is
made, and the checks expect the rdcuaud service started and its ports.
The XP legs are unchanged. That leg is written, not yet read.
See [the FD checks](../testing/midi-composite-binding.md).
