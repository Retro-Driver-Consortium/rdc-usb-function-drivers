# The USB Audio driver

`rdcuaud.sys`, "USB Audio (RDC)", for Windows 98 Second Edition, ME, 2000 and later, x86 and x64 (wording approved by the maintainers). It plays and records through a USB Audio 2.0 device, through a USB Audio 3.0 device (a full function or a BADD profile, below) and through a USB Audio 1.0 device on the systems where its class line is staged or where it is chosen by hand, in the formats and at the rates the device describes. It also takes the whole audio function, its MIDI included, so a class-compliant MIDI device with an audio control interface before its MIDIStreaming interface is this driver's (record 0050; see [midi.md](midi.md)).

Release 0.1.1.0 carries this EXPERIMENTAL driver in `audio/` for Windows 98 SE and ME, Windows 2000 to 10 x86, and Windows XP to 10 x64. The rdc-usb-windows 0.1.1.0 installer offers it in `USBDRV\audio` with the audio option unticked. See the [audio limitations](release-notes.md#audio-experimental).

Which devices `rdcuaud.inf` binds:

| System | What is bound |
|---|---|
| Windows 98 Second Edition, ME and 2000 | USB Audio 2.0's two class lines, USB Audio 3.0's class lines (protocol 30h: a full function, and each BADD profile 20h to 26h), and USB Audio 1.0's class line (`USB\Class_01&SubClass_01&Prot_00`), the 1.0 line in place of Windows' own `usbaudio.sys`, staged when the installer option is selected, with the uninstall binding a 1.0 device to Windows' own driver again |
| Windows XP and Server 2003, x86 and x64 | The same class lines and the hand-picked id |
| Windows Vista to 8.1, x86 and x64 | USB Audio 2.0's and 3.0's class lines and the hand-picked id; a 1.0 device is Windows' own `usbaudio.sys`'s unless chosen by hand |
| Windows 10 and later, x86 and x64 | The hand-picked id alone (Windows 10 has its own USB Audio 2.0 and 3.0 drivers) |

The first installation on Windows 98 Second Edition can ask for files
from the Windows 98 Second Edition CD. Insert the CD or point Setup
to `C:\WIN98` if the setup files are there.

On Windows 2000, selecting audio in the installer stages `rdcuaud.inf` before the first plug (record 0050, section 4.3). The installer's uninstall removes the staged INF and reinstalls every function bound to `rdcuaud.sys`.

The hand-picked id is `RDCUAUD_BY_HAND`, shown as "USB Audio device, class compliant (RDC)". A device's own ids are the manufacturer set's: the Roland UM-ONE mk2, a class-compliant MIDI-only function, is listed by `rdcumidm.inf` and bound to this driver (record 0050, section 10). Release 0.1.1.0 excludes `rdcumidm.inf`.

The playback mixer has volume and mute controls. The driver uses the device's controls where available and software attenuation for the remainder. The playback range stops at the highest device step at or below 0 dB; a device left above that step is lowered when it starts. On Windows XP, 2000, ME and 98 SE, USB audio devices start at their own volume each time they are plugged in or Windows starts. Set the volume in Volume Control.

The recording mixer offers hardware volume and mute when every selectable recording source has suitable controls. Its volume range includes the device's gain above 0 dB. A device with two or more selectable inputs offers a recording-source control, with inputs categorized by their terminal type (for example microphone, line or CD). A fixed recording input has no source chooser. The driver applies no software gain to recording and leaves unasked recording controls alone.

Levels and an explicitly selected recording source are restored after a suspend or device reset. They are kept in memory for this arrival only; the driver writes no saved mixer values to the registry. The first playback and recording endpoint of the function are used; filter names remain the installation file's names.

## Settings

In the device's driver key (`HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\Class\MEDIA\nnnn` on Windows 98 and ME, the device's driver key under `HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Control\Class\{4D36E96C-E325-11CE-BFC1-08002BE10318}\nnnn` on 2000 and later). All are written by the installation file at their defaults, never over a value already there, and read when the device starts. Names approved by the maintainers. A DWORD may be a `REG_DWORD` or the 4-byte binary value a Windows 9x INF writes. `RdcUsbAudioFeedbackLoss` and `RdcUsbAudioQueueGrow` take 0 or 1, any other value is read as 0; `RdcUsbAudioUac3` takes 0 or 1, any other value is read as 1; for the three times a value outside the range shown is taken as the nearer end, and 4294967295 (FFFFFFFF hexadecimal) is read as the default.

| Value | Default | What it does |
|---|---|---|
| `RdcUsbAudioQueueMs` | 32 | The milliseconds of audio kept queued to the USB stack, 16 to 128; the stream's buffer grows with it |
| `RdcUsbAudioFeedbackLoss` | 0 | What a stream does when an asynchronous device stops sending its rate: 0 the stream ends; 1 it plays on at the last rate the device gave |
| `RdcUsbAudioQueueGrow` | 0 | 1: when the USB stack falls behind, one more transfer is kept queued from then on, up to what the stream's buffer holds; 0: the queue stays as set |
| `RdcUsbAudioAltHoldMs` | 200 | The milliseconds a device's streaming setting is kept after it is chosen before another may be, 0 to 10,000 |
| `RdcUsbAudioAltReleaseMs` | 2000 | The milliseconds after a stream stops before the device's streaming setting is given back, 0 to 60,000; a stream started again before then starts without asking the device again |
| `RdcUsbMidiUmp` | 0 | 0: MIDI 1.0 alternate 0; 1: enable MIDI 2.0 alternate 1 when available, through the audio function table. MIDI 2.0 stays off by default until alternate 1 is read on a model or device |
| `RdcUsbAudioUac3` | 1 | 1 (the default): a USB Audio 3.0 device (a function whose AudioControl interface has protocol 30h) is opened, read and used as a 2.0 one; 0: the driver refuses a 3.0 function when it starts (answers "not supported"); to give a device back to Windows' own driver, remove this driver from it in Device Manager after setting the value |

## USB Audio 3.0

A 3.0 device is served as a 2.0 one: the driver reads its function (the AudioControl interface of protocol 30h, or a BADD function with no class-specific descriptors, whose profile comes from the function's IAD, subclass 20h to 26h, or is the generic I/O profile when Windows hands the driver a configuration without the IAD), asks the device for its cluster descriptors, brings its power domains to D0 before a stream, and plays and records in the formats it lists. BADD devices (headphones, speakers, microphones, headsets, headset adapters, speakerphones) play and record at 48 kHz in the formats their packet sizes give. The headset's side-tone controls and the headset adapter's insertion controls are not offered.

Windows 10 has its own USB Audio 3.0 driver, so on Windows 10 this driver serves a 3.0 device only when it is chosen by hand ("USB Audio device, class compliant (RDC)"). Set `RdcUsbAudioUac3` to 0 to have the driver refuse 3.0 devices when it starts.
