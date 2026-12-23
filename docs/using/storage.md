# USB storage

`rdcumsc.sys`: USB mass storage devices as disks, USB sticks, card reader slots, USB floppy drives and CD/DVD drives. It serves devices that use the Bulk-Only transport or CBI, the last with or without a completion interrupt. For a later release on Windows 95 and Windows NT 3.1 to 4.0 it also serves UAS through the same disk and CD upper sides when the bus presents them as UAS. On Windows 98 and later UAS is served by `rdcuas.sys`.

## Where it is installed

This driver is used for mass storage class devices on:

- Windows 98 Second Edition, offered by the installer where NUSB's storage is absent.

For a later release, rdc-winwdm loads it through `WINWDM.386` on Windows 95 and through `WDMHOST.SYS` on Windows NT 3.1 to 4.0. Windows 98 first edition support is also for release 2.

On Windows 98 Second Edition with NUSB, NUSB's storage is used. A machine with both, or one that cannot be told apart, is left as it is. Windows ME and Windows 2000 and later have their own USB storage driver and are not offered this one for mass storage class devices. The Realtek card readers below are not mass storage class devices: Windows ME has no driver for them, and the driver serves them there too.

The ids its installation file, `rdcumsc.inf`, binds are the Bulk-Only interfaces (class 08, protocol 50: subclasses 02, 04, 05 and 06, 04 for UFI floppy drives) and the CBI ones (protocols 00 and 01: subclasses 06 and 04, the last for UFI floppy drives). A UAS interface is not one of them: `rdcuas.sys` serves those on Windows 98 and later, with its own installation file. On Windows 95 and NT 3.1 to 4.0, rdc-usb-windows's `rdcumscw.inf` binds the storage class, including UAS, to `rdcumsc.sys`. RBC and QIC-157 tape interfaces are not bound.

## What it serves

Each mass storage interface is one device to the driver. A Bulk-Only device says how many logical units it has, from 1 to 16 (GET MAX LUN answers 0 to 15); a CBI device has one. Each logical unit that answers INQUIRY and reports a unit is a drive, with a medium or without one: an empty card reader slot is still a drive. A logical unit that reports no unit at its number is not shown.

A drive is a disk (a USB stick, a portable or desktop drive, a card reader's slot, a USB floppy drive with UFI) or a CD or DVD drive.

The Realtek USB card readers 0BDA:0129, 0BDA:0139 and 0BDA:0140, a vendor protocol and not the mass storage class, are served by the same driver, installed through `rdcurtsm.inf` on Windows 98 SE and ME once rdc-usb-windows's installer binds them. Windows 98 first edition, Windows 95 and NT 3.1 to 4.0 reader support is for release 2. Each reader is one SD card slot, a drive with or without a card. They are not served on Windows 2000 and later.

## What each system gives

| System | What it gives the system |
|---|---|
| Windows 98 SE, Windows ME for the Realtek card readers, and Windows 95 in release 2 | Each unit as a drive of the I/O Supervisor, with the drive letter the I/O Supervisor gives it. A removable unit keeps its letter from one medium to the next. A removable disk is checked for a new medium once a second; a CD or DVD drive is not checked this way and reports a change at its next command. A CD or DVD unit is installed with no driver in this release. |
| Windows NT 3.1 to 4.0 (release 2) | Each unit as a disk or CD-ROM drive of Windows NT's own disk and CD drivers, through a virtual SCSI port. Four disks and four CD or DVD drives at most. When a medium goes or comes back, the file system checks the volume again. |

## Removable media

A medium put into a drive or taken out is told to the system, so that the system reads the new medium before it uses it.

- On Windows 95 and 98, a read or write that was waiting for the drive when the medium changed is answered "medium changed" and is not run. The file system then checks the volume again.
- On Windows NT 3.1 to 4.0, every mounted volume of the drive is marked to be checked again: the same medium carries on, and another medium, or none, dismounts the old volume.

A disk's write protection is read when the device is attached and again for each new medium; a write to a protected medium fails. The system's flush and eject requests reach the drive.

## Settings

`RdcUsbStorageMaxTransferKB` is the largest amount of data the driver asks for in one Bulk-Only or CBI command, in KB. 0, the default, lets the driver choose by the device's speed: 64 KB at full or low speed, 120 KB at high speed and 1 MB at SuperSpeed. A value from 1 to 3 is taken as 4. A command carries at most 64 KB of data, whatever the value. A Realtek card reader reads no setting: its commands carry at most 64 KB, and the value written by its installation file is not read.

`RdcUsbStorageMaxDisks` is the number of disks Windows NT 3.1 to 4.0 can show: 4 by default, 1 to 8. CD and DVD drives take the places left of 8, so 4 of them by default. That side of the driver reads no stored value and takes the default.

The transfer setting is read from the device's driver key when the device starts, as a `REG_DWORD` or a four-byte `REG_BINARY` (the binary form is how Windows 98 stores it); a value of another form, or none, reads as the default. Unplug the device and plug it in again for a change to take effect. `rdcumsc.inf`, the installation file for Windows 98, writes the transfer setting at its default and never over a value already there; no installation file of this repository writes the other.

On Windows 95 and NT 3.1 to 4.0 the controller's
`RdcUsbForceBulkOnly` decides the transport. When the bus presents a drive
as UAS, the driver tries the UAS engine before its existing transports.
If the engine cannot open that interface, the driver tries Bulk-Only.
The engine's `RdcUsbUasNoAtaPassThrough` and `RdcUsbUasFastReset` settings
are read from the storage device's driver key. See [UAS](uas.md) for their
meaning and defaults. `rdcumscw.inf` writes both at 0 on these systems,
never over an existing value. `rdcumsc.inf` on Windows 98 writes neither.

The UAS path uses 64 KiB per command on Windows 95. On NT 3.1 to 4.0
it uses the bus transfer policy up to 2 MiB and falls back to 64 KiB
if the bus gives no valid answer. With a valid answer, a four-byte
`MaximumTransferLength` REG_DWORD in
`HKLM\SYSTEM\CurrentControlSet\Control\usbstor\VVVVPPPP` overrides
the bus size. The key names the USB VID and PID in four uppercase
hexadecimal digits each. Values from 65535 through 2097152 are rounded
to the nearest 4 KiB with ties upward.

The driver writes the five `RdcUsbUasCommandBytes`,
`RdcUsbUasCommandSource`, `RdcUsbUasCommandStatus`,
`RdcUsbUasDeviceLimit` and `RdcUsbUasDeviceLimitWhy` notes in the
device's own key as described in [USB Attached SCSI](uas.md).
On NT, each UAS drive splits reads and writes at its effective size.
The virtual SCSI port reports the largest effective size of its active
UAS targets in its port-wide capabilities.

`RdcUsbStorageSide` (and `RdcUsbUasSide` for the UAS driver) is not a setting. On Windows 95 the driver writes it itself, each time it starts, as a binary value in the hardware key of the USB device it serves, so that its port driver file `rdcumsio.pdr` (`rdcuasio.pdr`) finds the driver; no installation file writes it, and a value written by hand is never read in place of the driver's own. On Windows 98 and ME it is neither written nor read.

On Windows NT 3.1 to 4.0, if the native disk class image is already loaded but
has exposed no SCSI class disk, the driver can create the
volatile key `RdcUsbDiskClassAlias` to retry
loading the native class driver through an alternate path to the same
driver file. The key is under `HKLM\HARDWARE` on Windows NT 3.1 to 3.51
and under `HKLM\SYSTEM\CurrentControlSet\Services` on Windows NT 4.0.
The driver keeps the alias out of `Services` on Windows NT 3.1 to 3.51
because a volatile entry there stops the NT 3.50 and 3.51 loader at the
next start. If a name is already in use, the driver can retry with a
numbered suffix.
A successful alias lasts until reboot. The driver creates the key at
run time. Leave its creation and contents to the driver.

For a USB CD or DVD drive the driver can create the volatile key
`RdcUsbCdClassAlias` in the same way when the Windows CD class driver is
already running for another drive or was loaded without finding one. The
key is under `HKLM\HARDWARE` on Windows NT 3.1 to 3.51 and under
`HKLM\SYSTEM\CurrentControlSet\Services` on Windows NT 4.0. On Windows
NT 4.0 it holds a copy of the `Autorun` value of the `Cdrom` service.

## Own-IOS performance snapshots

On Windows 98 and ME, the storage image can publish its own-IOS
counters under `HKLM\SYSTEM\CurrentControlSet\Services\RdcUsb\UasPerf\Storage`.
Collection is off by default. A missing or unreadable switch leaves
counting, timing, the performance heartbeat and publication off.
Existing snapshots stay in the registry.

Set the machine-wide `RdcUsbUasPerf` DWORD to 1 under
`HKLM\SYSTEM\CurrentControlSet\Services\RdcUsb` and restart Windows
to enable collection. The driver also accepts a four-byte binary value.
The storage and Realtek card reader INFs overwrite the switch with
binary zero on every install or update, including from a test kit that
set it to 1. To keep collection on, set the value to 1 again after each
install or update and restart.
See the export steps in [USB Attached SCSI](uas.md#own-ios-performance-snapshots).

## Limits

- Booting Windows 95, Windows 98 and Windows ME from a USB disk is for release 2, including the USB-boot handoff on Windows 98 Second Edition and ME.
- A SCSI command block is 1 to 16 bytes; one of another length is refused.
- On Windows 95 and 98 a disk is served only with 512-byte blocks and a CD or DVD only with 2048; a medium of another block size is shown as no medium and noted once in the log.
- A device can be unplugged once Windows has stopped writing to it. Its drives leave the system and a request in flight fails with a device error; plugged in again, they come back.
- On Windows 98 SE, unplugging a device while Windows is still writing to it can end in a fatal exception 0E in the I/O Supervisor, and data on the device can be lost or its file system damaged. Let copies finish, then stop the device with the USB Tree (Action > Safely Remove in its window, or `RDCUTR32 /eject "id=<instance id>"` with the id from `RDCUTR32 /devices`), and unplug once its drive letter is gone. [Issue 0004](../issues/0004-98se-storage-pull-during-write.md)
- On Windows 95 and 98 a USB disk that the BIOS presents as an INT 13h drive is left to the BIOS's drive letters; the driver makes no drive for it, and notes it once in the log. The check uses the size in bytes as a stand-in for identity, so an unrelated disk of the same size as a BIOS drive is also left unserved, until the next start (record 0034, section 2.8).

## See also

The other user documents are listed in [README.md](README.md).
