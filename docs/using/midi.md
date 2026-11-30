# USB MIDI devices

`rdcumidi.sys`, "USB MIDI (RDC)" (name and wording approved by the maintainers): USB MIDI 1.0 devices as MIDI ports in Windows' MIDI interface. It is the driver for a MIDIStreaming interface with no audio control interface before it. A class-compliant MIDI device whose audio control and MIDIStreaming interfaces Windows makes one function of is `rdcuaud.sys`'s now, which serves the whole function, its MIDI included (record 0050; see [audio-driver.md](audio-driver.md)).

The driver is a PortCls minidriver over the MIDI 1.0 core. Programs reach it through the system's MIDI API as they reach the MIDI ports of an ordinary sound card.

## Systems

| System | What it gives the system |
|---|---|
| Windows 98 Second Edition, ME and 2000, x86 | A MIDIStreaming interface that Windows makes a device of its own as MIDI ports: one output port and one input port for each port the device has; any other such device by the id a user picks by hand (below, "Which devices are bound"). A class-compliant MIDI device with an audio control interface is `rdcuaud.sys`'s, by `rdcuaud.inf`'s class line where the installer stages it and by the manufacturer set's `rdcumidm.inf` when available |
| Windows XP and later, x86 and amd64 | The same, for a device whose id the user picks by hand in the installation file. A class-compliant device is left to Windows' own `usbaudio.sys` there, which serves MIDI |

The driver is for Windows 98 Second Edition and later; Windows 98 first edition is not a system it is for. Windows 95 and Windows NT 3.1 to 4.0 have no kernel streaming, and this project has no stand-in for it there, so they are not served. MIDI 2.0 is not served. A MIDI 2.0 device that keeps MIDI 1.0 on its first alternate is read as a MIDI 1.0 device.

## Which devices are bound

A class-compliant USB MIDI device has an audio control interface before its MIDIStreaming interface, and Windows makes one device of the two, named by the audio control interface: `USB\VID_v&PID_p&MI_nn`, with the same class ids as a USB speaker or microphone. Such a device is `rdcuaud.sys`'s (record 0050): that driver serves the whole function, its MIDI included, by `rdcuaud.inf`'s class line where the installer stages it (Windows 98 Second Edition, ME, 2000, XP and XP x64) and, on Windows 98 Second Edition, ME and 2000, by the manufacturer set's `rdcumidm.inf`, which lists the Roland UM-ONE mk2 in its class-compliant mode (`USB\VID_0582&PID_0168&MI_00`) and is installed only when it is chosen. Release 0.1.1.0 offers the experimental audio driver as an unticked installer option and excludes `rdcumidm.inf`.

This driver, `rdcumidi.sys`, binds a MIDIStreaming interface that Windows makes a device of its own (`USB\Class_01&SubClass_03&Prot_00`, a device with no audio control interface) by `rdcumidi.inf`'s class line. On Windows 98 Second Edition, ME and 2000:

- A MIDIStreaming interface of its own is bound by `rdcumidi.inf`'s class line.
- On Windows 98 Second Edition and ME, any other device of that kind is installed by hand once it is plugged in: in the Update Driver wizard for the device "USB Audio Device" whose id ends in `&MI_nn`, with this folder as the disk and all hardware shown, pick "USB MIDI device, class compliant (RDC)".
- On Windows 2000, any other device of that kind must be named before it is first plugged in. Windows 2000 has no USB MIDI driver of its own; a MIDI device that no installed file names goes to Windows' audio driver, which can stop Windows 2000 when it is installed for such a device, so the Update Driver wizard, which needs the device plugged in, is not the way there. Read the device's function id (`USB\VID_v&PID_p&MI_nn`, the `&MI_nn` of its MIDIStreaming interface) on another system, add a line `%UmOneTab%=RDCUMIDI,<that id>` (or one with a string of its own) to an INF that installs `rdcumidi.sys` and has it found before the plug: stage it with the RDC installer, or add the folder to Windows' own `DevicePath` value (`HKLM\Software\Microsoft\Windows\CurrentVersion`, a list of folders separated by semicolons) and restart. Then plug the device in.

## Ports

The driver takes the first MIDIStreaming interface of class 01h, subclass 03h and protocol 00h, whatever its interface number, and its lowest alternate setting that parses as MIDI 1.0. Every interface of the device Windows gives the driver is selected at its alternate setting 0. Alternate 0 is not selected with SET_INTERFACE, since a device with one alternate may refuse it.

Every cable of every data endpoint is a port: up to four data endpoints in each direction and up to 32 ports in each direction. A numbered port pairs the output port and the input port of that number, so a device with two output cables and two input cables gives two MIDI devices, each with an output and an input.

A port is named from its jack's string where the device has one, otherwise from the device's product string, with " MIDI n" added when several ports share the product name. The name ends with " (RDC)", as the names of these drivers do; a device with no usable product string has "USB MIDI" in place of it.

## Messages

- Bytes written by a program are turned into USB MIDI event packets, and the event packets read from the device are turned back into MIDI messages. Running status is expanded into complete messages.
- Real-time messages, the clock among them, pass through without disturbing a message that is still being assembled.
- A system exclusive message is sent and received whole through a ring of 4,096 bytes for each port in each direction.
- A full input ring drops a whole event and counts it on its port. The engine keeps counters of what each port received, sent, dropped and lost; they are not written to the registry.
- An output transfer that is stalled is sent again. Another output error loses the event, counted on its port. A write to a port whose pipe has ended takes the bytes and drops them.
- A port follows the MIDI stream's state: STOP, ACQUIRE, PAUSE and RUN. A write is taken only in RUN, and a read gives bytes only in RUN. ACQUIRE and PAUSE keep the messages already queued, and STOP drops them.
- Going to standby ends the input transfers; coming back to working starts them again.
- When the device is unplugged, a program can close its streams: writes are taken and dropped, reads give no bytes, RUN is refused as not ready, and leaving RUN is accepted.

## Settings

`RdcUsbMidiUmp` is a DWORD on the device's driver key. The installation
file supplies 0 without replacing an existing value. Value 1 enables the
USB MIDI 2.0 path described below; other values use the default 0. Restart
the device after changing it. `rdcumidi.sys` reads it directly; the MIDI
side of `rdcuaud.sys` reads it through the audio function table.

## Limits

- MIDI 1.0 only. MIDI 2.0 is not served.
- Windows 98 first edition, Windows 95 and Windows NT 3.1 to 4.0 are not served.
- On Windows XP and later only a MIDIStreaming interface of its own, by the id a user picks by hand, is bound by this driver; a class-compliant MIDI device with an audio control interface is `rdcuaud.sys`'s, and Windows' own `usbaudio.sys` serves it until that driver is chosen.
- On Windows 98 Second Edition, ME and 2000 a MIDIStreaming interface of its own is bound by `rdcumidi.inf`'s class line; a class-compliant MIDI device with an audio control interface is `rdcuaud.sys`'s.
- Up to four data endpoints in each direction and up to 32 ports in each direction.
- An input ring holds 4,096 bytes for each port in each direction; a full one drops a whole event.
- A stop or a pause of an output port returns once no transfer holds its bytes, at most 2 s later.
- An endpoint that keeps failing is tried again 100 ms apart and given up at the tenth failure, until one of its ports is set to RUN again.

## The installation file

`rdcumidi.inf`, in setup class `MEDIA`, installs the kernel service `rdcumidi`. Its `[Models]` section, read by Windows 98 Second Edition, ME and 2000, binds `USB\Class_01&SubClass_03&Prot_00` and a device id a user picks by hand; its XP and later sections, for x86 and amd64, list the hand-picked id alone. `rdcumidm.inf`, of the manufacturer set, now installs `rdcuaud.sys` with that driver's sections for the MIDI devices it lists, by their own `&MI_nn` ids, in its `[Models]` section alone (record 0050, section 10), so a listed MIDI device gets its audio too; it is installed from the folder that holds `rdcuaud.sys`. On Windows 98 Second Edition and ME the image is loaded through `*NTKERN` with `MMDEVLDR`; on Windows 2000 and later the file includes `ks.inf` and `wdmaudio.inf`.

See [README.md](README.md) for the other user documents.

## USB MIDI 2.0

RdcUsbMidiUmp is a DWORD on the device's driver key, written as 0 by
rdcumidi.inf. The default 0 uses MIDI 1.0 alternate 0. Value 1 permits
MIDI 2.0 alternate 1 when that alternate has a MIDI 2.0 header. Other
values use the default. A device without that alternate keeps MIDI 1.0.
Restart the device after changing the value. The MIDI core asks for the
MIDI 1.0 protocol when offered; otherwise it converts the MIDI 2.0 UMP
protocol to and from the MIDI bytes applications use. Active function
blocks supply ports, with group terminal blocks and then one port as
fallbacks (record 0050, section 6).
