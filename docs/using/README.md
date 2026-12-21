# Using the drivers

Documents for users: installation, settings, release notes and known limitations. Release 1 includes Windows 98 Second Edition and later, including the 32-bit editions of Windows Server 2003, Vista, 7, 8, 8.1 and 10, and every x64 target the kit supports. The serial driver also serves Windows 98 first edition, and Windows 95 retail and OSR2 through rdc-usb-windows with rdc-winwdm 1.6 or later. The other drivers on those systems, Windows NT 3.1 to 4.0 and other rdc-winwdm-based support are for release 2. Every value a driver reads is documented here (`AGENTS.md`).

- [audio-driver.md](audio-driver.md): the experimental USB Audio driver: its systems, device bindings and settings.
- [uac1-test-driver.md](uac1-test-driver.md): the USB Audio 1.0 driver for testing, Windows 98 Second Edition only: its settings.
- [midi.md](midi.md): USB MIDI 1.0 devices as MIDI ports, `rdcumidi.sys` for a MIDIStreaming interface of its own: the systems, the ports and messages, its settings and limits. A class-compliant MIDI device with an audio control interface is the audio driver's.
- [game-pad-driver.md](game-pad-driver.md): the game pad driver: the systems, what it serves, its settings.
- [hid-class-stand-in.md](hid-class-stand-in.md): the HID class stand-in, `HIDCLASS.SYS`, for Windows 95 and NT 3.1 to 4.0 (release 2): what it gives each system, its settings.
- [hid.md](hid.md): the HID core's keyboards, mice, tablets, touch screens and precision touchpads: what is served, its settings and limits.
- [serial-ports.md](serial-ports.md): USB serial adapters as COM ports, `rdcuser.sys`: what it gives each system, its settings.
- [printer-driver.md](printer-driver.md): USB printers as `USB001` and on, `rdcuprn.sys` and its port monitor: what it gives each system, its setting.
- [storage.md](storage.md): USB mass storage, `rdcumsc.sys`: the systems, what it serves, its settings and limits.
- [uas.md](uas.md): USB Attached SCSI drives, `rdcuas.sys`: what it serves, its settings and its limits.
- [webcam.md](webcam.md): USB Video Class cameras, `rdcuvdu.sys`: the systems, the formats and controls, its settings and limits.
- [release-notes.md](release-notes.md): what this release serves and on which systems, what's new, its known limitations, still image, what it does not carry, what was not tried in release 1, and what is release 2.
