These are the source repository's release notes, included for reference; their links point into the repository. For this package, see README.TXT.

# Release notes

The class drivers of the Retro Driver Consortium for Windows: what this release serves, on which systems, what it does not carry, and what is left for release 2. Its form follows rdc-usb-windows' release notes. What was read on which system belongs in the testing records, not here.

## This release

Release 1 (0.2.2.0), 2026-12-24

Every INF carries the shared version `0.2.2.0` from `src/include/rdcuver.h` in its `DriverVer` field, with the release's date in month/day/year format, and the drivers' version resources also use `0.2.2.0`. Every driver was rebuilt for this release. The x64 drivers and catalogs in the release archive carry a test signature from the RDC rdc-usb-function-drivers test certificate. Windows Vista and later x64 require the bundled certificate (`rdc-usb-function-drivers.cer` at the package root) and Test Mode. Windows XP x64 and Server 2003 x64 load the drivers as they are. The x86 files are unsigned.

## What this is

The USB class drivers of this repository, installed with the USB host controller drivers of rdc-usb-windows: mass storage, UAS, HID, game pads, serial ports, audio, MIDI, printers, UVC webcams, and the INF-only packages that bind a driver Windows already has. Each driver is a thin WDM front end over a core that knows no operating system; the same cores build into rdc-usb-dos's drivers for DOS and Windows 1 to 3.

## The systems

The experimental USB audio driver is in `audio/`. Each driver kind has a folder with a subfolder for each OS family it supports: `98-me/` for Windows 98 SE and ME, `nt-x86/` for 32-bit Windows 2000 to 10, including Server 2003, and `nt-x64/` for x64 Windows XP to 10, including Server 2003 x64. Each driver's family subfolder is a complete Have Disk set for its systems, except under `video/`, which holds the webcam driver and uses the INF supplied by rdc-usb-windows' installer. The INF-only packages bind drivers Windows already has.

Release 1 includes Windows 98 Second Edition and later, including the 32-bit editions of Windows Server 2003, Vista, 7, 8, 8.1 and 10, and every x64 target the kit supports. The serial driver also serves Windows 98 first edition, and Windows 95 retail and OSR2 when rdc-usb-windows installs it with rdc-winwdm 1.6 or later. The other drivers on those systems, Windows NT 3.1 to 4.0 and other rdc-winwdm-based support are for release 2.

| Driver | Systems |
|---|---|
| Mass storage, `rdcumsc.sys` | Windows 98 Second Edition without NUSB for mass storage class devices. Windows 98 Second Edition and ME for Realtek USB card readers 0BDA:0129, 0BDA:0139 and 0BDA:0140 through `rdcurtsm.inf` |
| UAS, `rdcuas.sys` | On Windows 98 Second Edition and Windows ME, the driver exposes disk units through the I/O Supervisor. On Windows 2000 and later, x86 and x64, the system's own disk and CD drivers bind the units. Windows 8 and later have their own UAS driver |
| Game pads, `rdcupad.sys` | Windows 98 Second Edition, ME and 2000, and XP and Vista in 32 and 64 bits |
| Serial ports, `rdcuser.sys` | Windows 98 first edition, Second Edition and ME (VCOMM), Windows 2000 and XP x86, and Windows XP x64 and 64-bit Windows Vista and 7 |
| Audio, `rdcuaud.sys` (experimental) | Windows 98 SE and ME, Windows 2000 to 10 x86, and Windows XP to 10 x64. Windows 10 uses the manual model. |
| MIDI, `rdcumidi.sys` | Windows 98 Second Edition and later, x86 and x64 |
| Printers, `rdcuprn.sys` and `rdcuprmn.dll` | Windows 98 Second Edition; Windows ME uses `rdcuprnm.inf` with its own `usbprint.sys` |
| Webcams, `rdcuvdu.sys` with `tools/rdcucam.exe` | Windows 98 Second Edition, ME, 2000 and XP before SP2, x86 |
| USB Audio 1.0 test driver, `rdcuuac1.sys` | Windows 98 Second Edition only |
| INF-only packages | The floppy, printer, CDC (including `rdcucdcm.inf` for Windows 2000 x86), RNDIS and PTP camera INFs, each for the systems it names |

The USB Audio 1.0 test driver (`test/uac1/98-me/`) is copied by the installer and not installed.

## What's new

### Release 0.2.2.0

- The drivers in this release archive work as in 0.2.1.0. Their version and date move to those of rdc-usb-windows 0.2.2.0.
- **Windows 95 and NT 3.1 to 4.0, USB touch pads and touch screens.** The HID class driver (`hidclass.sys`) that rdc-usb-windows installs now marks a USB touch pad or touch screen in the registry, so that touch software can find it.

### Release 0.2.1.0

- Windows NT 3.1 to 4.0: a USB CD or DVD drive gets a drive letter when the USB driver starts after Windows, also when the PC has no other CD drive.
- **64-bit Windows, USB serial adapters.** They now also work on Windows XP x64 and 64-bit Windows Vista and 7. The files are in `serial/nt-x64/`. Vista and 7 need Test Mode.
- **Windows NT 3.1 to 4.0 (with rdc-winwdm), USB serial ports keep their COM numbers.** An adapter that is unplugged and plugged in again gets the same COM number, and the number stays reserved for it while it is away.
- **USB serial ports use less memory.** CDC-ACM ports, and on Windows 95, 98 and ME all ports except FTDI ones, now set aside only one USB packet for each read. `RdcUsbSerialRxSize` has no effect on them.

### Release 0.2.0.0

- **Serial ports of Windows' own kind (Windows 98 first edition, Second Edition and ME).** Each port is now listed under Ports (COM & LPT) in Device Manager, and 16-bit programs can open it. The number skips COM names the computer already uses, and an adapter keeps its number. A new port driver, `rdcusrpd.vxd`, comes with `rdcuser.sys` and `rdcuser9.inf` in `serial/98-me/`. Windows 98 first edition is new for this driver. See [USB serial ports](serial-ports.md) (record 0038, section 11).
- **USB serial ports on Windows 95.** They work on Windows 95 with rdc-winwdm 1.6 or later, installed by rdc-usb-windows. This kit alone does not install them there.
- **More USB serial adapters.** WCH CH340 and CH341, MCT U232, Belkin and Peracom, ARK3116, OTi6858, Fintek F81232, MosChip and Exar XR21V141x adapters, and more FTDI and Prolific ids. The Silicon Labs id 10C4:80A9 is no longer listed.
- **Multi-port MosChip adapters.** Each channel is a COM port of its own with its own kept number.
- **Windows 2000 and XP x86, two serial installation files.** `rdcuser2.inf` installs the adapter under Multi-port serial adapters, and the new `rdcuserc.inf` installs its ports under Ports (COM & LPT). Keep both beside `rdcuser.sys`, and stage `rdcuserc.inf` before installing the adapter. Four MosChip-family adapters are now bound by their ids.
- **Serial port behavior.** Fixes for hardware and software flow control, breaks, parity events, and the state after an unplug or a device reset.

### Release 0.1.9.0

- **USB disks under load (Windows 98 SE and ME).** On Windows 98 SE, a Bulk-Only disk served by `rdcumsc.sys` could stop under load, at a cache flush, with "Error Reading Disk". The cause found is fixed: Windows can run file-system code on the driver's worker thread while that thread is idle, and when that code waited for a read from the same disk, nothing was left to serve the read until the I/O Supervisor gave it up after 20 seconds. A second worker thread now serves the disk in that time. See "Mass storage" under "Known limitations" for what is left. `rdcuas.sys` and the other drivers that use the same WDM host on Windows 98 SE and ME have the second worker too (record 0031, section 18; rdc-usb-windows issue 0103).
- **Waits that Windows 98 ends early (Windows 98 SE and ME).** Windows 98 can return from a wait with no time limit before the thing waited for has happened. These drivers now wait again before they use an answer or free its memory (record 0031, section 18). The game pad driver and the USB Audio 1.0 test driver still have such waits of their own (see "Known limitations").
- **Audio and MIDI calls on the driver's own thread.** When Windows stops an audio stream, stops or pauses a MIDI stream, or changes the power state on a thread of the driver that is already at work, the change can now be queued to run after the current operation. Before, the call could wait for itself. A stream start or an audio mixer request made there is answered as busy (record 0031, section 18).
- **Fewer timer calls for each disk command (Windows 98 SE and ME).** On the I/O Supervisor side, `rdcuas.sys` and `rdcumsc.sys` now leave their watchdog timer armed when the disk goes idle, and do not set it for work they are about to do anyway. This is expected to raise throughput; no figure is stated for it (record 0104, section 2).
- **UAS start log.** When a drive starts, `rdcuas.sys` writes to the debugger's log how its request for the USB host driver's transfer size ended and, where it applies, how its query for the streams extension ended (record 0104, section 3). This applies on every system the driver serves.
- **Webcam pictures after a failed transfer (Windows 98 SE, ME, 2000 and XP before SP2).** When a bulk transfer from the camera fails, `rdcuvdu.sys` now drops the damaged picture instead of passing it on as good, and discards data up to the end of the interrupted block or a limit. On bulk and isochronous cameras, a picture whose start may have been lost is dropped too. When the camera is stopped after a failed bulk transfer that may have halted its endpoint, the driver asks the USB stack to clear the halt. See "Webcams" under "Known limitations" ([issue 0008](../issues/0008-failed-bulk-video-transfer.md)).
- **Drive letters on Windows NT 3.1 to 4.0 (release 2 work, with rdc-winwdm).** On Windows NT 3.1, a USB disk that was unplugged and plugged in again could lose its drive letter; `rdcumsc.sys` now reads the disk's geometry before its partitions, and the letter comes back. On Windows NT 3.1 to 4.0, when a USB disk is attached while Windows starts and the part of the registry that names the Windows version is not loaded yet, the driver now tries again while the disk is present, then loads Windows' disk driver if it is needed and looks for partitions to give drive letters (records 0029 and 0091).
- **Keyboard input is not logged.** The HID code in `hidclass.sys` and `rdcuhdu.sys`, which rdc-usb-windows carries for Windows 95 and Windows NT 3.1 to 4.0, had trace lines that gave the codes of the keys pressed. No setting turned them on. The lines now hold the event, its time and, for a report, its length (record 0110).

### Release 0.1.8.0

- **The UAS watchdog timer is armed once, not on every turn (Windows 98 SE and ME).** On the I/O Supervisor side of `rdcuas.sys`, each scan for overdue commands set the engine's one-shot timer again, twice per command. The engine now keeps the due time of the timer it armed and sets it again only for an earlier deadline, after it fires or when an expiry is over a second late, and cancels it when no command is outstanding (record 0089, section 18.6). An improvement in throughput is expected; the reading is owed, and this release states no figure for it.
- **A millisecond clock in the per-command path.** The UAS and storage drivers (`rdcuas.sys` and `rdcumsc.sys`) read the tick count scaled to milliseconds, in place of the interrupt-time clock that Windows 98 can back by a slow timer chip, for the engine's deadlines and the host's timer arithmetic. The x86 and amd64 images of both drivers carry it, so it applies on every system they serve (the amd64 images read the full count); the I/O Supervisor side is Windows 98 SE and ME only. Every deadline on that path is in seconds or tolerates an error of one step (record 0089, section 18.1).
- **Performance counters, off by default.** With `RdcUsbUasPerf` set to 1, `rdcuas.sys` also counts per-URB stages, the gap between commands and the preamble of each turn by kind; the registry snapshot is version 5 (records 0089 and 0095). With the setting off, nothing is counted.
- **Measurement builds, not in the package.** Retiring a finished piece in the completion routine and taking the calldown turn straight from the request routine are built only as opt-in measurement variants. A real-machine reading gave them no gain over the default, so both stay off in every shipped image (record 0089, section 18.5).

### Release 0.1.7.0

- **A failed or short write is no longer forgotten by the cache flush.** The storage driver (`rdcumsc.sys`) now marks a drive as holding unflushed data when a write is issued to it, not when the write succeeds. A write that fails, or completes only in part, and is followed by a cache flush or by removing the drive, is no longer taken as nothing to flush when the drive answers that flush with a write-protected refusal: the flush is reported as failed, and it stays failed until a SYNCHRONIZE CACHE succeeds. Writes include the following commands: WRITE, WRITE AND VERIFY, WRITE SAME, COMPARE AND WRITE, UNMAP, FORMAT UNIT, REASSIGN BLOCKS, WRITE LONG, ERASE, SANITIZE, and an ATA PASS-THROUGH that sends data to the drive (record 0103). This applies to the storage unit: `rdcumsc.sys` on every system it serves, and `rdcuas.sys` on Windows 98 SE and ME. On Windows 2000 and later, `rdcuas.sys` sends the writes of Windows' own disk drivers straight to the UAS engine and does not keep the mark; there a flush is answered by that path's own rules.
- **When a refused write leaves nothing to flush.** The mark is taken back, so a write-protected drive's flush still succeeds, only in these cases. The command was never sent: the driver or the transport refused it first, synchronous or not. That covers a UAS command that found no buffer, ran out of time, was refused or answered locally by the UAS engine, or was removed from the queue before it got a slot, and a Bulk-Only or CBI command whose own command block timed out before it was sent or was refused by the USB stack before the stack accepted it, and a UAS command that the drive answered with BUSY or TASK SET FULL before it asked for the data (on a SuperSpeed drive that uses streams the data is posted with the command, so a write that carries data stays marked; the rule holds without streams and for commands with no data). A command block the stack accepted counts as sent, whatever the transfer then reports. Otherwise the drive refused a write that carries data with current DATA PROTECT sense (27h/00h to 02h) that is complete (descriptor format: at least eight bytes; fixed format: the additional sense length covers the ASC and ASCQ, so at least 14 bytes with byte 7 of at least 6) and there is no sign that data moved. On Bulk-Only that includes a valid status that says failed with the whole length as residue and no bytes moved, as long as the drive has not shown bogus residues; the driver cannot check this against the drive's cache. A write that may have moved data stays marked whatever the medium's write protection. So does a refused write-class command with no data stage, and so does any refusal that follows an earlier write that is still marked. A later successful SYNCHRONIZE CACHE clears the mark.
- **What counts as data that may have moved.** Bytes reported, progress or uncertainty reported by the transport, and a UAS write cancelled after data may have moved with no bytes reported. A Bulk-Only write whose status comes back failed with a residue below the requested length, a Bulk-Only write that failed with a residue the drive's reports cannot be trusted for, a Bulk-Only write that stalled while its data was moving, a CBI write that failed after its command was accepted, and a write-class command with no data stage that was sent and failed, on Bulk-Only, CBI or UAS, also count. No data stage is judged from the command itself (FORMAT UNIT without a parameter list, WRITE SAME with NDOB, UNMAP or ANCHOR set, ERASE, SANITIZE except OVERWRITE, WRITE LONG with WR_UNCOR set) and from the data the caller gave. All of these count with or without a time limit on the request. A flush that returns sense with no readable key is reported as failed.
- **Ejected drives.** A drive that has been ejected is still flushed on a repeated prepare for removal or on removal if a write reached it, instead of the flush being skipped.

### Release 0.1.6.0

- **Worker joins by fact on Windows 98 SE and ME.** The worker-thread joins of the shared WDM host (`rdcuclwh.c`), the storage power worker (`rdcumswd.c`) and the UAS front end (`rdcuasfd.c`) wait on the thread object only where the kernel is NT and reports WDM 1.10 or later; on Windows 98 and ME, whatever WDM level a raised-level shim reports, they keep their exit-event joins. This removes the controller disable and removal faults read on 98 SE and ME (record 0102, section 1; commit c5df7a7c, merged at 730990bb).
- **Video worker end on Windows 9x.** The video stream's thread (`rdcuvdsm.c`) joins by its Exited event and ends through a tail call, so no image code runs after the signal; both saved thread fields are cleared before the creation handle is closed (record 0102; commits c5df7a7c and 25a0c7ca).
- **Platform initialisation in the HID minidriver.** The HID minidriver image calls `RdcuPlatInit`, so its platform answer is set before a join is chosen (record 0102; commit c5df7a7c).
- **No driver change for the UAS path reading.** The storage set's UAS path was read on Windows 95 and NT 3.1 to 4.0 through rdc-usb-windows Setup; this added a rig and a testing record only (task 18.7, `docs/testing/storage-uas-path.md`; commit 21596f22).
- **Known issue 0004 recorded.** On Windows 98 SE, unplugging a USB disk served by `rdcumsc.sys` while Windows is still writing to it can end in a fatal exception 0E; the issue record gives the USB Tree workaround. See the mass storage limits below. Nothing in the drivers changes for it (`docs/issues/0004-98se-storage-pull-during-write.md`).
- **Testing records.** The join-platform record and its guest readings are in `docs/testing/join-platform.md` (commits b50805b7, 212f8113, 660184ee, a4bc71a6 and d6d0ca2a).

### Release 0.1.5.0

- **Faster UAS on Windows 98 SE and ME.** On the I/O Supervisor side, `rdcuas.sys` and `rdcumsc.sys` turn each finished disk piece inline in the URB adapter's deferred call, so one deferred hop per piece is gone (2.5 to 1.5 on ME, 2.68 to 1.67 on 98 SE); the adapter's own run is bounded and resumes from a timer (record 0089, section 17). Measured in the emulator, UASLOAD read and write throughput rose from 0 to about 16 percent, of the order of the run-to-run spread; no hardware times exist yet (testing record `uas-98me-speed-stage2`). The gap to xHCI98's UAS driver stays a known limit (see the UAS limits below).
- **CDC serial ports by protocol.** `rdcucdc.inf` and `rdcuser9.inf` bind a CDC-ACM function by the ACM subclass with each protocol an ACM port uses (00 to 06 and FE) and no longer by a protocol-less line, so an RNDIS control interface (protocol FF) is not given to a serial driver. A vendor's ACM port of protocol FF is reached by its id or the manual model. `rdcuser.sys` refuses an interface of protocol FF only where an RNDIS association groups it (record 0101).
- **RNDIS INF.** `rdcurnds.inf` is unchanged apart from its version stamp; its check now reads the INF's own sections and every bus's compatible-id projection against record 0100, so class-02 RNDIS devices without an interface association are held to the INF's lines.

### Release 0.1.4.0

- **Larger UAS requests on Windows 98 SE and ME, by setting.** `RdcUsbUasMaxRequestKB` (64, 128, 256, 512 or 1024 KiB; 64 by default) raises the size of a disk request the own-IOS side of `rdcuas.sys` takes from the I/O Supervisor. Each deferred piece's data is copied once, with faster copies and fewer clears (record 0089). See [USB Attached SCSI drives](uas.md).
- **Performance snapshots, off by default.** On Windows 98 SE and ME, `rdcuas.sys` and `rdcumsc.sys` can publish their own-IOS counters in the registry when `RdcUsbUasPerf` is set to 1. Every installation or update of the UAS, storage and card reader INFs sets the switch back to off (record 0095). With it off the drivers count and time nothing.
- **Quieter I/O Supervisor logs.** A healthy request no longer writes its callback and submit lines; slow, failed and stopped requests still do. The trace heartbeat stops when the I/O Supervisor session ends or the driver unloads (record 0094).
- **Write-protected drives and the cache flush.** `rdcumsc.sys` takes a write-protected answer (DATA PROTECT 27h/00h to 02h) to SYNCHRONIZE CACHE as nothing to flush when no write to that drive has succeeded since its last flush; after such a write the answer is reported as a failure (record 0004, section 13).
- **For rdc-usb-windows's Windows NT 3.1 to 4.0 package (release 2 work).** Under rdc-winwdm's host, `rdcumsc.sys` gives each USB disk a node the USB Tree can remove: the removal flushes, locks and dismounts the disk's volumes and is refused while a file is open (record 0097). The disk class alias key is made under `HKLM\HARDWARE`, not under `Services`, where it stopped Windows NT 3.50 and 3.51 at the next start (record 0098). The CDC-ECM network miniport `rdcutnet.sys` is now a class driver that rdc-usb-windows carries for USB Ethernet on NT 3.1 to 4.0, with reset recovery and a watchdog for a stuck send (record 0096).

### Release 0.1.3.0

- **USB Audio 3.0 in the audio driver.** `rdcuaud.sys` and `rdcuaud.inf` bind USB Audio 3.0 functions (a full function and each BADD profile) on Windows 98 SE to 8.1, x86 and x64, beside 2.0 and 1.0; Windows 10 keeps its own driver for 3.0 and uses this one by the hand-picked id. `RdcUsbAudioUac3` is on by default and stays as the off switch. A BADD function whose configuration reaches the driver without its IAD (read on Windows XP; Windows 10 takes the same path, not read on its own) is read as the generic I/O profile (record 0090).
- **UAS on Windows 98 SE and ME under write load.** The disk data path of the I/O Supervisor side no longer depends on the unit's worker thread to launch each command, which stopped being scheduled under heavy write load and ended in a request time-out (record 0089). Each request is stamped at publication with interrupts off, no dropped write was seen in the readings. This does not fix the separate fault still open as issue 0001, nor the read-back mismatch of issue 0002 (see the UAS known limitations).

### Release 0.1.2.0

- **UAS no longer waits forever after a controller reset.** A transfer that `rdcuas.sys` had kept is handed back once its lower request returns, so a Windows XP guest no longer hangs after the controller resets under it (record 0086).
- **UAS on Windows 98 SE and ME.** One model line serves the UAS hardware id; the Windows Map model is only in the lab INF (record 0085). The I/O Supervisor side keeps its transfer blocks reserved, applies a 40 second deadline to each request with a watchdog, retries transient failures, and holds teardown while a drive is removed under it (records 0079 and 0084).
- **UAS optical burning on Windows 2000 to 7** has per-operation timeout ceilings and optical-aware recovery (record 0083).
- **UAS drives kept across standby** on a strong identity, including removable drives with a medium (record 0078).
- **Version.** The drivers changed in this release carry `0.1.2.0` in `DriverVer` and in their version resources. The drivers and INF sets that did not change since 0.1.1.0 (the CDC, floppy, RNDIS and PTP INFs, the game pad for Windows 98 SE, ME and 32-bit Windows 2000 and later, the USB Audio 1.0 test driver and the camera viewer) are the same files as in 0.1.1.0.

### Release 0.1.1.0

- **USB audio (EXPERIMENTAL).** `rdcuaud.sys` and `rdcuaud.inf` add USB Audio 1.0 and 2.0 playback and recording. The rdc-usb-windows 0.1.1.0 installer offers it in `USBDRV\audio` with the audio option unticked. The x64 driver and `rdcuaud.cat` are signed with the same test certificate as the other x64 drivers.
- Every INF was restamped, all drivers were rebuilt at 0.1.1.0, and the x64 catalogs were re-signed. The existing drivers have no functional changes.

### Release 0.1.0.0

- **Mass storage of the project's own.** One driver for Bulk-Only, CBI and UFI drives, with reset recovery for each transport, medium changes, write protection, media past 2 TB, safe removal and a flush after a unit attention. Its upper side reaches the I/O Supervisor on Windows 98 Second Edition. Its installation file, `rdcumsc.inf`, is written; [storage.md](storage.md) says where the driver is installed.
- **UAS.** `rdcuas.sys` serves USB Attached SCSI drives: streams at SuperSpeed and a streamless transport at High Speed, task management, reset recovery and timeouts. On Windows 2000 and later each unit is a device that the system's own disk and CD drivers bind. On Windows 98 Second Edition and Windows ME, `rdcuasio.inf` binds disk units to `rdcuasio.pdr`, which passes I/O Supervisor events to the upper side in `rdcuas.sys`. The front end calls the engine's suspend and resume routines on power transitions.

  The installer copies UAS by default as part of the basic set. It stages the RDC driver where Windows has no UAS driver of its own. In this release that covers Windows 98 SE, ME, 2000, XP, Vista and 7. Windows 8 to 11 keep Windows' UASPStor driver.
- **Game pads.** `rdcupad.sys` serves Xbox-protocol USB pads: the Xbox 360 wired pad and wireless receiver on Windows 98 Second Edition, ME and 2000, and Xbox One and Series pads there and on XP and Vista. Six settings choose the pad's layout, its triggers, how Windows sees it and a dead zone.
- **Serial ports.** `rdcuser.sys` serves CDC-ACM devices and FTDI, Prolific PL2303 and Silicon Labs CP210x bridges as COM ports. On Windows 98 SE and ME the ports are VCOMM's when the installation turns that side on; on Windows 2000 and XP x86 each port is a COM port with the name the system looks up. CDC-ACM devices on Windows 2000 and later stay with Windows' own `usbser.sys`, which `rdcucdc.inf` binds.
- **MIDI.** `rdcumidi.sys` serves USB MIDI 1.0 devices as MIDI ports on Windows 98 Second Edition and later, x86 and x64. It is built from the MIDI core's codec, descriptor parser and engine.
- **The USB Audio 1.0 test driver.** `rdcuuac1.sys` is usb-wdm-free's USB Audio 1.0 driver, kept for testing on Windows 98 Second Edition. The installer copies it and does not install it; its README says how to install it by hand and how to go back to Windows' own driver. It is not a sound driver for general use.
- **INF-only packages.** INFs that bind a driver Windows already has: three for USB floppy drives (`rdcuflp9.inf`, `rdcuflpm.inf`, `rdcuflpn.inf`), one for USB printers on Windows ME (`rdcuprnm.inf`), one for CDC-ACM serial devices (`rdcucdc.inf`), one that binds listed CDC-ACM composite boards as whole devices to Windows 2000 x86's `usbser.sys` (`rdcucdcm.inf`), one for RNDIS network devices (`rdcurnds.inf`), and one for PTP cameras on Windows ME (`rdcuptpm.inf`, written here).

## Known limitations

These are the limits of the drivers as they stand in this release. What has not been seen working in a running system is listed in the testing records; this file carries no testing status of its own.

### Mass storage

- For mass storage class devices, the driver is for Windows 98 Second Edition without NUSB. Windows ME and Windows 2000 and later keep their own storage drivers, and on Windows 98 Second Edition with NUSB, NUSB's drivers keep the drives.
- On Windows 98 SE the installer uses `rdcumsc.inf` to bind Bulk-Only and CBI where NUSB storage is absent. On Windows 98 Second Edition and later, `rdcuas.inf` supplies the separate RDC binding for UAS interfaces. A drive presented as Bulk-Only uses the mass storage driver installed for it. See [USB storage](storage.md).
- A CD drive that refuses a lock or an eject is reported to the program; a disk's refusal is answered as success.
- A failed SYNCHRONIZE CACHE is reported, with these exceptions: ILLEGAL REQUEST 20h/00h and 24h/00h, and NOT READY with 3Ah (no medium), are taken as "nothing to flush"; an explicit NO SENSE or RECOVERED ERROR answer is taken as completed; and a write-protected answer (DATA PROTECT 27h/00h to 02h) is taken as nothing to flush only when no write that may have changed the drive has been issued since its last flush. A flush that answers with sense that has no readable key is reported as failed.
- A refused write to a write-protected card or stick, or a refused write-class command with no data stage, can leave the drive marked as holding unflushed data on Bulk-Only and CBI drives and, on Windows 98 SE and ME, on UAS drives. The commands with no data stage are FORMAT UNIT without a parameter list, WRITE SAME with NDOB, UNMAP or ANCHOR set, ERASE, SANITIZE other than OVERWRITE, and WRITE LONG with WR_UNCOR set; REASSIGN BLOCKS and WRITE LONG without WR_UNCOR count as having no data only when they are sent without a buffer. The drive stays marked when the driver cannot show that nothing was written: the reader took the write's data before refusing it, reported only a partial residue or a residue the driver already distrusts, or answered with deferred, truncated or incomplete sense; a CBI reader that stalls its data stage after accepting the command is marked even if it truthfully reports no bytes; and a refusal that follows an earlier write that is still marked does not clear it. A write that was never sent leaves nothing marked, and neither does a write that transferred nothing and was refused with complete current DATA PROTECT sense. On Bulk-Only that needs a valid failed status giving the whole length as residue, from a drive not yet seen to give bogus residues; on UAS it needs a refusal before the drive asked for the data; on CBI it needs a refused command block with no data movement. The mark stays while the drive keeps refusing its cache flush, so Safely Remove through the USB Tree or `RDCUTR32 /eject` fails and unplugging the drive is then the way out. A SYNCHRONIZE CACHE that succeeds clears the mark, and Safely Remove then works. [Issue 0005](../issues/0005-write-protected-card-safe-removal.md)
- On Windows 98 Second Edition, unplugging a USB disk served by `rdcumsc.sys` while Windows is still writing to it, as during a large copy, can end in Disk Write Error and then a fatal exception 0E in the I/O Supervisor, a fault in VMM or a black screen with an hourglass; the system does not recover and data on the disk can be lost. Let copies finish, then stop the disk with the USB Tree (Action > Safely Remove, or `RDCUTR32 /eject "id=<instance id>"` with the id from `RDCUTR32 /devices`) and unplug once its drive letter is gone. A fix is planned for a later function-driver release. On Windows ME, where Windows' own storage driver serves USB sticks, a pull during a copy can hang the system whatever the driver (rdc-usb-windows issue 0076). [Issue 0004](../issues/0004-98se-storage-pull-during-write.md)
- On Windows 98 SE and ME, a read that Windows makes from the same disk can still wait for the I/O Supervisor's 20-second time-out when Windows makes it on a driver thread that is in the middle of another request, on the thread that does the driver's deferred work, or while it holds both worker threads (record 0031, section 18).
- On Windows NT 3.1 to 4.0 with rdc-winwdm, when the USB stack never hands back a cancelled transfer, `rdcumsc.sys` ends the request with an error and its memory can be used again. If the USB stack then uses the transfer after all, it can read or damage that memory. The buffer the driver reads partitions with has the same risk. [Issue 0006](../issues/0006-nt-virtual-scsi-kept-buffer.md)

### UAS

- At SuperSpeed a device that grants fewer than two streams, or whose acknowledgments disagree, is refused.
- On Windows 98 Second Edition and Windows ME, `rdcuasio.inf` installs CD and DVD units without a driver. If the system gives `rdcuas.sys` no way to reach the I/O Supervisor, it lists the units in its log and the disks are unavailable. See [USB Attached SCSI drives](uas.md).
- UAS disk throughput on Windows 98 Second Edition and Windows ME is below that of xHCI98's UAS driver on the same systems. It is a known limit of this release (maintainers: "Ship with 5.9 as a known limit"); the inline turn of release 0.1.5.0 narrows the gap and the watchdog change of release 0.1.8.0 is expected to narrow it (the reading is owed), and the work continues as rdc-usb-windows's task 5.9 (record 0089, section 17).
- The watchdog change of release 0.1.9.0 is expected to narrow this gap further (record 0104, section 2).
- Known issue 0001: under long UAS write load on Windows 98 Second Edition and Windows ME with the 16 KiB piece setting (`RdcUsbUasMaxPieceKB=16`), a Windows 9x fatal exception has been seen on the emulator, on Windows ME with the release code and on Windows 98 SE only with experimental builds. The cause is not known and it is not fixed; runs at the default piece size were clean (`docs/issues/0001-9x-piece16-ring3-fault.md`).
- Known issue 0002: on Windows ME under the same 16 KiB piece load, a read-back mismatch has followed a reported Disk Write Error in the same pass, at the bytes of a write the guest never made. It is not fixed; runs at the default piece size were clean (`docs/issues/0002-me-piece16-readback-mismatch.md`).

### Game pads

- There is no rumble, no force feedback and no XInput.
- The wireless receiver appears as four game controllers whether or not a pad is switched on.
- An axis of an empty slot of the receiver reads 0, not its middle.
- Elite paddles, the Share button and the profile button are not read.
- On Windows 98 Second Edition under Windows' own UHCI driver a 360-protocol pad may show as "USB Composite Device" until the INF is chosen for it.
- The 64-bit image carries a test signature. 64-bit Vista needs the bundled certificate and Test Mode.
- On Windows 98 SE and ME, the driver can take a wait that Windows ends early as the end of a USB request, and free memory that is still in use. [Issue 0007](../issues/0007-9x-untimed-wait-status.md)

### Serial ports

- On Windows 98 and ME, two single-port adapters of different makes that report the same serial number share one saved COM number. See [USB serial ports](serial-ports.md#two-adapters-can-share-a-saved-com-number).
- On Windows 98 Second Edition and ME with Windows' own USB drivers, two identical adapters without serial numbers can exchange COM numbers when they are plugged in the other way round. If only one of them is plugged in, it can get the number the other one had. See [USB serial ports](serial-ports.md).
- On Windows 98 SE and ME, receiving from a CDC-ACM device can stall after a burst whose length is a whole number of USB packets.
- Windows 98's HyperTerminal offers COM1 to COM4 only; a higher port is reached through a program that opens it by name.
- A port is opened by one program at a time.
- On Windows 2000 and XP x86, only four MosChip-family adapters are bound by their ids. Choose the manual model for the others.

### Audio (experimental)

- On Windows XP, 2000, ME and 98 SE, USB audio devices start at their own volume each time they are plugged in or Windows starts. Set the volume in Volume Control.
- With a Creative Sound Blaster X4 passed through to a virtual Windows XP SP3 machine, recording can stall and time out on EHCI or xHCI when the USB passthrough stops delivering audio data (F6).
- Through Windows XP SP3's EHCI driver in a virtual machine, the X4 can deliver audio to the application at half the expected rate. A five-second capture can take about ten seconds (F9).
- Windows XP SP3 with RDC xHCI in a virtual machine can leave the X4 without a playback or recording device in Windows audio applications.
- On Windows Vista through 8.1, USB Audio 1.0 devices require manual selection. On Windows 10, both USB Audio 1.0 and 2.0 devices require manual selection.

### MIDI

- On Windows XP and later Windows' own `usbaudio.sys` serves MIDIStreaming interfaces; only the by-hand model is listed there.
- MIDI 2.0 is not scheduled.
- On Windows 98 Second Edition, unplugging a MIDI device while MIDI input is open makes the system hang. Unplugging with output only is clean. Close MIDI programs before unplugging. This is fixed on Windows ME. A native input path for Windows 9x is planned for a later release.

### Webcams

- **Draft.** On Windows 2000 SP4's own USB stack, a camera whose first interface is VideoControl binds as one device and provides video. Its built-in microphone has no separate driver. The RDC USB host drivers expose the video and microphone separately so both work. [USB Video Class cameras](webcam.md)
- After a failed bulk transfer, a camera can give no more pictures until it is stopped and started again. If the first failure arrives when the driver is already closing the camera's endpoint, a second stop and start can be needed. A damaged picture can still be shown when a bulk camera does not end its blocks of data with a short packet. [Issue 0008](../issues/0008-failed-bulk-video-transfer.md)
- On Windows 98 SE, unplugging a camera while the viewer previews can leave the viewer open and Windows unable to finish shutting down; close the viewer before you unplug the camera, and if Windows hangs, switch the computer off. [Issue 0009](../issues/0009-98se-camera-unplug-during-preview.md)

### The USB Audio 1.0 test driver

- It is for Windows 98 Second Edition only, and it is for testing: the installer copies it and does not install it.
- The first play after the install, before a restart, finds no sound device; after the restart every play works.
- Each stream begins with a hole of silence, 10 to 18 ms long and 14 ms in most streams; the sound goes on after it with its phase moved by the hole's length.
- The last 0 to 11 ms of a tone can be missing from a capture.
- The driver can take a wait that Windows ends early as the end of a USB request or of a thread, or as a lock it holds, and use or free memory that is still in use. [Issue 0007](../issues/0007-9x-untimed-wait-status.md)

### INF-only packages

- `rdcuflp9.inf` installs on Windows 98 Second Edition even where the storage pack's files are absent, and the drive does not start until a storage pack supplies `USBSTOR.SYS`, `USBNTMAP.SYS` and `USBMPHLP.PDR`.

## Still image

- **USB Video Class cameras:** these are video capture cameras, not a still image path. [webcam.md](webcam.md) says what the webcam driver serves and on which systems.
- **Scanners:** no driver and no installation file of this release serves a USB scanner. A scanner uses its maker's driver over Windows' own still image framework (`usbscan.sys` with the still image classes and WIA); install the scanner maker's driver.
- **PTP cameras on Windows ME:** `rdcuptpm.inf` offers USB camera class interfaces (class 06h, subclass 01h, protocol 01h) to Windows ME's own PTP camera path, `ptpusd.dll` over `usbscan.sys`. The INF installs no file of its own and sets no value of its own.
- **PTP cameras on Windows XP:** Windows' own `ptpusb.inf` binds them; this release adds nothing there.
- **PTP cameras on Windows 98 Second Edition and Windows 2000:** not served in this release.

## What this release does not carry

- **The MIDI-only product INF.** `rdcumidm.inf` provides product-specific bindings to `rdcuaud.sys` and is outside this package.
- **USB network drivers.** No production USB network driver is carried: they come from a separate pack. The CDC-ECM miniport `rdcutnet.sys` belongs to the test set and is never staged or bound.
- **A still image core.** Windows ME's PTP camera INF is this release's only still image item (see "Still image").
- **Windows 3.x.** It is release 2 (see "Release 2").

## Untested parts

The parts of the package not tried when the release was made are listed in `docs/testing/untested-release-1.md`; what was tried is in the test records under `docs/testing/`. This file carries no testing status of its own.

## Release 2

- **Booting Windows 95, Windows 98 and Windows ME from a USB disk** is for release 2, including the USB-boot handoff on Windows 98 Second Edition and ME.
- **Windows 3.0 and 3.1 in 386 enhanced mode.** They are release 2. The keyboard and pointer there are rdc-usb-dos's own; the Windows 3.x upper sides this repository plans run on WINWDM installed by the user.
- **A still image path of this repository's own**, if the maintainers want it: a PTP user-mode driver for Windows 98 and 2000, a `usbscan.sys` stand-in for Windows 95 and NT 3.1 to 4.0, and a core if one is written later, are left for a later release.

## Other later-release support

- On Windows 95 and Windows NT 3.1 to 4.0, rdc-winwdm loads the storage and HID drivers, and on Windows NT 3.1 to 4.0 the serial driver. The storage driver also serves drives the bus presents as UAS. On Windows NT a serial adapter keeps its COM number; a new one gets the lowest free number.
- **A HID class for Windows 95 and NT 3.1 to 4.0.** `HIDCLASS.SYS` gives those systems the HID class they lack, and `rdcuhdu.sys` drives USB HID devices on it. On Windows NT 3.1 to 4.0 a USB keyboard and pointer reach the system's own keyboard and mouse class drivers; on Windows 95 keys go to VKD and pointer events to VMOUSE. See [HID class stand-in](hid-class-stand-in.md) for its settings and limits.
- The rdc-winwdm stream class, NDIS host, WPA and WDM 1.20 supplements are for a later release.

### HID class stand-in limitations

- On Windows NT 3.1 to 4.0 buttons 4 and 5 are not given, and the wheel only on NT 4.0.
- A device whose keyboard or pointer sits beside other collections has those collections' reports dropped; a device with no keyboard or pointer is started and not read, and no program can open such a collection yet.
- The system's keyboard and mouse class drivers must serve more than one port: `ConnectMultiplePorts` 1 under their `Parameters` keys. The stand-in writes a log line for each that is not 1 and never writes them itself.
- A SuperSpeed mouse opened with `RdcUsbHidMouseInterval` may be opened with no burst where its companion descriptor is outside the copy read.

## Licensing

The code is under the GNU General Public License version 2 or later, and the documents under Creative Commons Attribution 4.0; the statements are in `README.md`, "Licence", `LICENSE` and `LICENSE-docs.md`. Code that arrived from another project keeps its own notices, and its source and licence are recorded in the project's provenance record.
