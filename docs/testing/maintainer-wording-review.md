# User-visible wording approval

**Status: Approved by the maintainers** (roadmap question 1333).

The inventory below records the wording covered by the approval and where
it was marked when collected. Line references describe those earlier
markings. The approval also covers the audited audio, MIDI, printer and
webcam user pages and the display strings in the serial INFs.

Additional files covered by the approval include:

- Class INFs: `rdcumsc.inf`, `rdcumsio.inf`, `rdcuaud.inf`, `rdcuprn.inf`,
  `rdcuser2.inf`, `rdcuser9.inf` and `rdcuasio.inf`.
- Manufacturer INFs: `rdcumidm.inf` and `rdcurtsm.inf`.
- Audio version resource: `rdcuaud.rc`.
- Test INFs: `RDCUMSP.INF`, `RDCUMSPC.INF`, `RDCUMST.INF` and `RDCUSRT.INF`.

The rule is `AGENTS.md`, "How work is done": user-visible strings
(installation files, the names Windows shows, readme texts) are the
maintainers' wording, and new ones are drafts until approved (`AGENTS.md`
lines 102 and 103). A name that arrives from a parent project is a proposal
until the maintainers decide it (`AGENTS.md`, "Names").

## How the collection was made

The repository was searched for the words `draft`, `proposal`, `proposed`,
`until the maintainers approve` and `the maintainers' to word`, and the
installation files, version resources, user pages, README lists and setting
names were read in full for wording a user sees. A place is listed when its
own text marks the wording a draft or a proposal, or when the record that
governs it does.

Not listed: the class-driver contract's drafts (0.2 and 0.3), the design
records whose status line says "proposed", and internal identifiers and file
names that no user meets. The contract's draft mark
(`RDCUCL_CONTRACT_DRAFT`) says nothing about user-visible wording.

## Device Manager names, product strings and port names

| Where the user meets it | Wording marked | Marked at |
|---|---|---|
| `uac1` test driver, Device Manager's device name | "USB Audio 1.0 for testing (RDC)" | `docs/using/uac1-test-driver.md:3` ("a draft, as every string of it"); `docs/design/0015-test-set-and-uac1.md:87` |
| `uac1`, a device's name made at run time | the product string with " test (RDC)" after it; with no usable product string, "USB Audio 1.0 test (RDC)" | `docs/using/uac1-test-driver.md:19`; roadmap question 251 |
| MIDI front end, the device | "USB MIDI (RDC)" | `src/class/midi/rdcumidi.inf:15-16,130` |
| MIDI front end, the service's display name | "USB MIDI 1.0 driver (RDC)" | `src/class/midi/rdcumidi.inf:131` |
| MIDI front end, the two models | "USB MIDI device (RDC)"; "USB MIDI device, class compliant (RDC)" | `src/class/midi/rdcumidi.inf:132-133` |
| MIDI front end, a port's name | the device's name with " (RDC)" after it, cut to 31 characters | roadmap question 391; `src/class/midi/rdcumdco.h:92` |
| MIDI front end, the version resource | "USB MIDI 1.0 driver (RDC)"; "Retro Driver Consortium USB drivers" | `src/class/midi/rdcumidi.rc:5,20,25` |
| UAS front end, the device | "USB Attached SCSI Storage (RDC)" | `src/basic/uas/rdcuas.inf:20,90`; `docs/design/0030-uas-wdm-front-end.md:129`; `docs/design/0037-uas-front-end-first-step.md:100` |
| UAS front end, the service's display name | "USB Attached SCSI Driver (RDC)" | `src/basic/uas/rdcuas.inf:91` |
| UAS front end, the disk | "RDC USB Attached SCSI Driver Disk" | `src/basic/uas/rdcuas.inf:89` |
| PTP camera INF, the camera | "Digital still camera (PTP) (RDC)" | `src/class/inf/rdcuptpm.inf:50`; `docs/design/0045-still-image.md:65,113` |
| PTP camera INF, its two events | "Digital still camera connected (RDC)"; "Digital still camera disconnected (RDC)" | `src/class/inf/rdcuptpm.inf:51-52`; `docs/design/0045-still-image.md:65` |
| Test miniport, the device | "RDC USB Ethernet test miniport (RDC)" | `src/test/net/rdcutnet/rdcutnet.inf:61`; `docs/design/0039-usb-network-on-nt-and-95.md:149`; roadmap question 726 |
| Webcam driver, the device (not built yet) | "USB Video Class camera (RDC)" | `docs/design/0044-webcams-on-98-and-later.md:120,122` |
| Printer driver, the devices (not built yet) | the device names with " (RDC)" | `docs/design/0040-printer-core-and-upward-interface.md:132` |
| Storage rig INF, the device and its service | "USB storage, class rig test only (RDC)" both | `tests/guests/winwdm/RDCUMST.INF:49-50`, marked at `:9-10` |
| Storage probe INF, the device | "USB storage probe, test only (RDC)" | `tests/guests/msprobe/RDCUMSP.INF:30`, marked at `:7-8` |

## Installation files and version resources

The following entries describe file-wide draft markers at the time of
collection, so each string above and each further string in the file is covered:

- `src/basic/uas/rdcuas.inf`, line 20. The provider is not a draft: "Retro
  Driver Consortium" is decided (`README.md`, "Names").
- `src/class/midi/rdcumidi.inf`, lines 15 and 16, and its version resource
  `src/class/midi/rdcumidi.rc`, line 5. The provider and CompanyName are not
  drafts.
- `src/test/audio/uac1/uac1wdm.inf` and `src/test/audio/uac1/uac1wdm.rc`:
  record 0015, sections 4 and 5.4, marks the test set's strings and names as
  drafts; the INF's `Device` and `Disk` strings and the resource's
  `FileDescription` and `ProductName` are the ones a user sees
  (`uac1wdm.inf:104-105`; `uac1wdm.rc:17,22`).

The INF-only packages carry their names as proposals in
`src/class/inf/README.md:17`: `rdcucdc.inf`, `rdcuflp9.inf`, `rdcuflpm.inf`,
`rdcuflpn.inf`, `rdcuprnm.inf`, `rdcurnds.inf` and `rdcuptpm.inf`. Their
display strings include the board names of `rdcucdc.inf`, "Arduino Uno R3
(USB serial) (RDC)" among them, and `rdcuprnm.inf`'s "USB printing support
(RDC)"; the PTP camera's names are above. `rdcuptpm.inf` is the one whose
display names the record itself calls drafts
(`docs/design/0045-still-image.md:65,113`).

`src/test/net/rdcutnet/rdcutnet.inf` has the display name above and the disk
name "RDC USB Ethernet test miniport disk" (`:62`); the record marks the name
shown a draft (`docs/design/0039-usb-network-on-nt-and-95.md:149`).

The two test rig INFs above are marked test-only and carry a draft display
name in their head comments.

Not marked:

- `src/class/serial/rdcuser9.inf` and `rdcuser2.inf` carry no draft comment.
  `docs/design/0013-serial-core-from-usbcom.md:28` puts "the INFs'
  user-visible strings" with the maintainers, while
  `docs/design/0038-serial-upper-sides-nt-95.md:9` accepts the file names,
  settings and switch, not the display strings. No approval of the display
  strings was found. This is a gap in the marking, not a decision.
- `src/manufacturer/gamepad/rdcupad/rdcupad9.inf`, `rdcupad2.inf` and
  `rdcupadx.inf` were accepted by the maintainers; see "Marked, then
  approved".
- The storage front end's INF is `src/basic/storage/rdcumsc.inf`; its head
  comment says its names are drafts until the maintainers approve them.
- The HID minidriver's installation file is rdc-usb-windows's installer's
  (`docs/design/0036-hid-minidriver.md:52`).

## Release image file descriptions

**Status: Approved by the maintainers** (roadmap question 1348).

| Version resource | Approved `FileDescription` |
|---|---|
| `src/basic/storage/rdcumsc.rc` | USB mass storage driver (RDC) |
| `src/basic/storage/rdcumsio.rc` | USB mass storage I/O Supervisor port driver (RDC) |
| `src/class/printer/rdcuprmn.rc` | USB Printer Port (RDC) |
| `src/class/printer/rdcuprn.rc` | USB printing support (RDC) |
| `src/class/serial/rdcuser.rc` | USB serial driver (RDC) |
| `src/class/serial/rdcusrpd.rc` | USB serial VCOMM port driver (RDC) |
| `src/class/uas/rdcuas.rc` | USB Attached SCSI Driver (RDC) |
| `src/class/uas/rdcuasio.rc` | USB Attached SCSI I/O Supervisor port driver (RDC) |
| `src/class/video/rdcucam.rc` | RDC Camera Viewer |
| `src/class/video/rdcuvdu.rc` | USB Video Class camera (RDC) |

## Setting names

| Setting | Where it is read | Marked at |
|---|---|---|
| `RdcUsbAudioQueueMs`, `RdcUsbAudioRealtime`, `RdcUsbAudioVolAboveZero`, `RdcUsbAudioLevel`, `RdcUsbAudioLevelPnn` and `RdcUsbAudioFailOnTimeout` | the `uac1` test driver | `docs/using/uac1-test-driver.md:11-15`, named proposed at `:7` (roadmap questions 233 and 252); `docs/design/0015-test-set-and-uac1.md:169` |
| `RdcUsbAudioM0Stage`, `RdcUsbAudioM0Status`, `RdcUsbAudioM0Config`, `RdcUsbAudioM0Parse`, `RdcUsbAudioBuild`, `RdcUsbAudioUsbStats`, `RdcUsbAudioUsbStatsIn`, `RdcUsbAudioStreams`, `RdcUsbAudioWaits`, `RdcUsbAudioVolMap`, `RdcUsbAudioVolMapC`, `RdcUsbAudioVolMapCnn`, `RdcUsbAudioName`, `RdcUsbAudioNameStatus`, `RdcUsbAudioNameDevnode` and `RdcUsbAudioFailed`, the diagnostics | the `uac1` test driver | `docs/using/uac1-test-driver.md:17`, under the names proposed at `:7`: question 252 for the ones beyond question 233's four (`M0Stage`, `M0Parse`, `UsbStats` and `Build`, `docs/design/0015-test-set-and-uac1.md:169`); `docs/design/0015-test-set-and-uac1.md:236` |
| the audio core's `RdcUsbAudio...` names, the queue's and the loss policy's among them | the class set's audio core, with its front end | `docs/design/0043-audio-stream-engine.md:85` ("The names are drafts for the maintainers' wording") |
| `RdcUsbHidMouseInterval`, `RdcUsbHidReportWheel` | the HID core | `docs/design/0005-hid-core-from-usbnt.md:83,107,171` ("proposed names, the maintainers' to decide") |
| `RdcUsbHidTouchHoldTime` | the HID core | `docs/design/0005-hid-core-from-usbnt.md:339` ("a proposed name, as H2's are") |
| `RdcUsbHidPollMs` | the HID class stand-in | `src/basic/standin/hidclass/rdcuhcsp.h:99` ("a draft name"); `docs/design/0023-hid-class-stand-in.md:230`; documented at `docs/using/hid-class-stand-in.md:20` |
| `RdcUsbPrinterResetOnCancel` | the printer's port monitor (not built yet) | `docs/design/0040-printer-core-and-upward-interface.md:132` |

`docs/using/hid-class-stand-in.md` presents the three HID settings without a
draft mark, although two of the names are proposed and one is a draft name in
their records. `RdcUsbHidReportWheel` is read by the glue
(`src/basic/hid/rdcuhdsg.c:308,641`) but is not in `docs/using/`.

## User documents and readme texts

- `docs/using/uac1-test-driver.md` marks its wording as draft at line 3
  and its setting names as proposed at line 7.
- `docs/using/release-notes.md` marks its wording as draft at line 3.
- The readme that goes to the user beside the `uac1` driver,
  `src/test/audio/uac1/README.TXT`, is marked a draft in
  `src/test/README.md:16`. Record 0015, section 4, drafts its heading:
  "Drivers for testing. The installer copies them and does not install them."
- The other user pages - `docs/using/game-pad-driver.md`,
  `docs/using/serial-ports.md`, `docs/using/hid-class-stand-in.md`,
  and `docs/using/README.md` - carry no draft mark.
- The README lists in which the drafts are recorded are
  `src/test/README.md:16` (the `uac1` readme), `src/class/inf/README.md:17`
  (the INF-only packages' names), `src/basic/uas/README.md:19` (the UAS INF's
  strings), `src/basic/hid/README.md:12` (`rdcuhdu.sys`, a proposed name) and
  the design records' name tables below.
- There is no `DISK.TXT` in this repository, and no installer of its own.
  The installer and its page, log and summary are rdc-usb-windows's.

## Installer wording planned here

Record 0015, section 4 (`docs/design/0015-test-set-and-uac1.md:85-89`),
drafts the test set's wording to the user:

- the folder on the system, named `TEST`;
- the readme heading quoted above;
- the line on the installer's class drivers page and in its log and summary,
  "copied for testing, not installed", with the member's folder.

These are the installer strings this repository drafts; the installer itself
and its other strings are rdc-usb-windows's (record 0015, section 4, and
rdc-usb-windows's record 0012, section 11.10).

## Output file names marked as proposals

A user meets these in the installation folder or the installer's list, and
`AGENTS.md`, "Names", makes a new name the maintainers':

| Name | Marked at |
|---|---|
| `rdcuuac1.sys`, `rdcuuac1.inf` | `docs/design/0015-test-set-and-uac1.md:169`; roadmap question 233 |
| `rdcuas.sys`, `rdcuas.inf` and the front end's files, the enumerator `RDCUUAS` among them | `docs/design/0030-uas-wdm-front-end.md:60-72` ("each a proposal until the maintainers decide it") |
| `rdcumidi.sys`, `rdcumidi.inf` | `docs/design/0020-midi-core.md:166` ("the names are drafts") |
| `rdcumsc.sys` | `docs/design/0029-storage-wdm-front-end.md:190` ("a proposed name") |
| `rdcuhdu.sys` | `docs/design/0036-hid-minidriver.md:52,77` ("a proposal until they decide it") |
| `rdcuprn.sys`, `rdcuprn.inf`, `rdcuprmn.dll` and the monitor's spooler name | `docs/design/0040-printer-core-and-upward-interface.md:132` |
| `rdcuvdu.sys`, `rdcuvdu.inf` | `docs/design/0044-webcams-on-98-and-later.md:118-122`; roadmap question 842 |
| `rdcutnet.sys`, `rdcutnet.inf` | `docs/design/0039-usb-network-on-nt-and-95.md:149`; roadmap question 726 |

## Approved before this decision

These were drafts or proposals and the maintainers have since decided them;
a later change should not mark them again.

- **Game pad driver.** The names, strings and settings are accepted:
  `docs/design/0018-game-pads-from-xpad98.md:14,86` (maintainers: "Accept
  (Recommended)"), question 332; `src/manufacturer/gamepad/README.md:16`.
  The strings are "Game Pad (RDC)", "Wireless Game Pad Receiver (RDC)", "USB
  game pad driver (RDC)", "Retro Driver Consortium drivers" and the six
  `RdcUsbPad...` settings.
- **Serial core.** Its name, the three settings, the file names and
  `RdcUsbSerialVcomm` are accepted: `docs/design/0038-serial-upper-sides-nt-95.md:9`
  (maintainers: "Accept all (Recommended)"); `docs/design/0013-serial-core-from-usbcom.md:232`.
- **UAS settings.** `RdcUsbUasNoAtaPassThrough`, `RdcUsbUasFastReset` and the
  notes are accepted: `docs/design/0030-uas-wdm-front-end.md:13`
  (maintainers: "Accept all (Recommended)"). `rdcuas.inf` writes the two
  accepted settings at 0 in its Windows 98 and NT installation sections.
- **Storage settings.** `RdcUsbStorageMaxDisks`, `RdcUsbStorageUseUas` and
  `RdcUsbStorageMaxTransferKB` are accepted:
  `docs/design/0004-storage-core-from-usbnt.md:220`; `docs/roadmap.md:490-491`
  (rdc-usb-windows's question 45, maintainers: "Accept all").
- **Provider and suffix.** "Retro Driver Consortium" and the " (RDC)" suffix
  are decided (`README.md`, "Names", lines 25 and 26).
- **`HIDCLASS.SYS` and `HIDPARSE.SYS`.** These are Windows' own framework
  names, taken with the class's export, not proposals
  (`docs/design/0023-hid-class-stand-in.md:145`).

## Gaps at the time of collection

- The serial INFs' display strings carry no draft mark and no recorded
  approval, while the records put them with the maintainers (see
  "Installation files and version resources").
- `docs/using/hid-class-stand-in.md` documents proposed and draft setting
  names without saying so, and `RdcUsbHidReportWheel` is not documented
  there at all though the glue reads it.
- There is no `docs/using/` page yet for the class set's audio, so its
  settings, where they exist, are not documented; record 0043 says the audio
  names are documented with the front end.
- The UAS INF's other strings remain drafts.
- No `DISK.TXT` and no installer strings of this repository exist; the
  installer's own wording is rdc-usb-windows's.
