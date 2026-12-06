# USB Attached SCSI drives

`rdcuas.sys`: the USB Attached SCSI (UAS) storage driver.

UAS is the USB mass-storage transport of class 08h, subclass 06h and protocol 62h, in which a drive's SCSI commands and their answers travel in information units over four pipes: command, status, data-in and data-out. This driver binds that interface and carries every command and answer through the UAS core, written to the USB Attached SCSI Protocol 1.0 specification.

## What it serves, and on which systems

`rdcuas.inf` binds the driver to a USB device or function whose interface Windows is told is Mass Storage, SCSI, UAS: `USB\Class_08&SubClass_06&Prot_62`. In release 1 the driver serves drives on Windows 98 SE, Windows ME and Windows 2000 and later. Windows 98 first edition support is for release 2. The installer copies UAS by default as part of the basic set. It stages the RDC driver where Windows has no UAS driver of its own. In this release that covers Windows 98 SE, ME, 2000, XP, Vista and 7. Windows 8 to 11 keep Windows' UASPStor driver.

On Windows 2000 and later the driver makes a device for each logical unit, and the system's own `disk.inf` and `cdrom.inf` bind their class drivers to it.

On Windows 98 SE and ME the INF loads the image through `*NTKERN` and `NTMPDriver` and the driver binds the interface. In own-IOS mode it gives each logical unit to the I/O Supervisor as a drive, with the drive letter the I/O Supervisor gives it, through the same upper side as the mass storage driver's (see [storage.md](storage.md)), built into `rdcuas.sys` under names of its own, and a port driver file beside it, `RDCUASIO.PDR`, that passes the I/O Supervisor's events to it. A removable disk is checked for a new medium once a second. A CD or DVD unit is installed with no driver in this release. Where the system gives the driver no way to the I/O Supervisor, the driver names each unit in its log only, and the drive is not available for storage.

For a later release on Windows 95 and NT 3.1 to 4.0, `rdcumsc.sys` serves drives that the bus presents as UAS. See [USB storage](storage.md).

## CD and DVD recording from 0.1.2.0 (draft)

When the RDC UAS driver serves a CD or DVD writer on Windows 2000, XP,
Vista or 7, the Windows CD-ROM class driver serves the drive. Use an
SPTI recording program on Windows 2000, the Windows XP CD burning
wizard for CDs on XP, or IMAPI2 on Vista and 7. UAS CD/DVD burning is
unavailable on Windows 9x.

From 0.1.2.0 the shipping qualification table is empty. Every device
that can accept only one command at a time follows question 1430(a)
during a long synchronous optical command. The command continues and
I/O to other logical units queues without an added timeout until a
usable slot returns or a cancel, removal, power change or the caller's
own cutoff ends the wait. The driver uses private IMMED polling for a
device and command only after a recorded reading supports a matching
entry and that entry is added to the table.

## Starting a drive

1. The driver walks the configuration descriptor and finds the interface's UAS alternate setting and its four pipes: command, status, data-in and data-out.
2. It asks for the transfer policy and applies the device setting before configuration. It then selects the UAS alternate setting and opens the four pipes. The resulting limit bounds the data pipes.
3. At SuperSpeed or faster it opens the device's streams (see below).
4. It asks the drive for its logical units (see below).
5. On Windows 2000 and later it makes a device for each logical unit; on Windows 98 SE and ME it publishes units for the selected installation mode.

## Streams

At SuperSpeed or faster the driver queries the streams of the status, data-in and data-out pipes and opens them. Each command's status read and data transfer then go on the stream of its tag, so several commands are in flight at once; one tag is kept for task management. A drive that offers fewer than 2 streams, or whose streamed open is acknowledged for some of the pipes and not all, does not start: the interface is left at alternate 0.

Below SuperSpeed the driver runs without streams: no stream is opened, one command is in flight at a time, and a shared status read serves it. A READ READY or WRITE READY for the command's tag releases its data transfer.

## A drive that offers UAS and Bulk-Only

Most UAS drives offer Bulk-Only at alternate setting 0 and UAS at alternate setting 1. On this project's xHCI controller driver, the controller driver chooses the transport and tells Windows the interface is UAS where the drive can run it, so this driver binds the drive and selects its UAS alternate setting. On another USB stack (Windows' own controller drivers, or one that does not choose the transport), Windows sees only the Bulk-Only alternate setting, and the drive runs Bulk-Only under the Bulk-Only driver installed on that system (see [USB storage](storage.md)); this driver is not offered for it there. The INF names no Bulk-Only id, so no Bulk-Only drive is taken from the storage driver.

Where the driver does not start on the interface (no UAS alternate, fewer than 2 streams at SuperSpeed, or acknowledgments that disagree), it leaves the interface at alternate 0, and a drive with a Bulk-Only alternate can run there under the storage driver. This driver arranges no other binding itself: the Bulk-Only service depends on a storage driver being installed for the drive.

## Logical units

The driver asks the drive for its logical units with REPORT LUNS, then asks each for its INQUIRY data, and keeps those whose peripheral qualifier is 0, up to 8.

In own-IOS mode each unit is a child device under the enumerator `RDCUUAS`: `RDCUUAS\IosDisk` for a disk, `RDCUUAS\IosCdRom` for a CD or DVD drive, which `rdcuasio.inf` binds.

In mapper mode each qualified disk also has the compatible hardware ID `USBSTOR\GenDisk` for the Microsoft mapper.

On Windows 2000 and later each unit is a device of its own. Its id is under the enumerator `RDCUUAS` and ends in a generic id for its peripheral type (`GenDisk` for a disk, `GenCdRom` for a CD or DVD drive), which the system's own `disk.inf` or `cdrom.inf` binds.

The driver reads the drive's USB serial number string at each start. A unit made while the drive gave one has an instance id of that serial and the unit's number and is reported as unique, so Windows keeps the same device for the drive on any port; a unit made without one has the unit's number alone, and Windows makes it unique under the port. A unit keeps the instance id it was made with for as long as it stands. The serial is also given in the unit's storage device property.

## Keeping a drive across standby

When the xHCI controller re-initializes on wake, UAS can keep the mounted
volume if the bus recognizes the device and every open logical unit passes
the identity check. For fixed and removable units with media, the driver
compares the serial source and bytes, capacity, and a CRC of the first
logical block. It uses the unit serial first, then the SCSI device
identification page, then the USB serial string. An empty reader can stay
attached if its serial identity matches and it is empty at both points.

A medium change reported by the drive, a missing identity, or a failed
wake check makes the drive enumerate again. Selective suspend does not
help across standby. The bus refuses retention if the device was
selectively suspended or armed for wake.

## Windows 98 and ME installation modes

Setup from 0.1.2.0 uses the RDC I/O Supervisor path, the only model in
the shipped INF. For lab use on a qualified stack, prepare
`src/basic/uas/lab/rdcuasmp.inf` as described in
[record 0085](../design/0085-uas-single-9x-model.md) and point Have Disk
to that INF. The "USB Attached SCSI Storage, Windows Map (RDC)" model
uses the installed Microsoft USB storage mapper and publishes fixed
disks. Optical and removable LUNs on the same UAS function are omitted. The mapper model advertises
a 64 KiB transfer limit and rejects program SCSI and ATA pass-through
and SMART IOCTLs.

| Hardware-key value | Default | Meaning |
|---|---|---|
| `RdcUsbUasMapper` | 0 | 0 selects own-IOS. 1 selects the Microsoft mapper for the whole UAS function. |

The mapper INF model sets this value as a four-byte REG_BINARY and
specifies the USBNTMAP.SYS upper filter. The driver also accepts a
REG_DWORD. It reads the value from the device hardware key on START.
The first selection lasts for the life of the device object.
Reinstalling the own-IOS model by hand leaves both the upperfilters
entry and RdcUsbUasMapper in place. Clear both entries when switching
back to own-IOS by hand. NT ignores this value.

## The drive's own settings

The drive has two recovery and pass-through settings. Each accepts 0 or 1 and defaults to 0.

`rdcuas.inf` writes both, 0, in the drive's own hardware key: on Windows 98 and ME the device's key under `HKLM\Enum\USB`, as a four-byte binary value; on Windows 2000 and later its `Device Parameters` key under `HKLM\SYSTEM\CurrentControlSet\Enum\USB`, as a `REG_DWORD`. It writes neither over a value already there, so a value set by the user is kept when the driver is installed again. The driver reads both at every start of the drive, as a `REG_DWORD` or as a binary value of four bytes; a value that is absent, of another form, or outside 0 to 1 reads as 0. A changed value takes effect at the drive's next start (unplug and replug the drive, or disable and enable it in Device Manager).

| Value | Default | Range | What it does |
|---|---|---|---|
| `RdcUsbUasNoAtaPassThrough` | 0 | 0 or 1 | 1: an ATA PASS-THROUGH (12) or (16) command, a program's ATA pass-through and the SMART requests among them, is answered by the driver with no contact with the drive, with CHECK CONDITION and the sense ILLEGAL REQUEST, INVALID FIELD IN CDB; an ATA pass-through request then returns the ATA registers Error 04h and Status 51h, a SMART command is answered as not supported, and the SMART version request itself is answered as not supported. For a drive that misbehaves when it is sent an ATA command |
| `RdcUsbUasFastReset` | 0 | 0 or 1 | 1: an answered ABORT TASK arms the device reset for the next timeout before any command ends GOOD; a command whose final information unit is in waits at most 5 s for its data transfer's cancel, then the device reset |

At each start the driver asks the bus for its transfer policy, then reads
`MaximumTransferLength` under
`HKLM\SYSTEM\CurrentControlSet\Control\usbstor\VVVVPPPP`, with the
device's VID and PID as four uppercase hexadecimal digits each. A four-byte
`REG_DWORD` from 65535 to 2097152 is used only with a valid bus answer.
It is rounded to the nearest 4 KiB with ties upward and replaces the bus
size. The effective size is the smallest of the policy result, the engine
capacity and the adapter ceiling. Windows 2000 and later can use up to
2 MiB per command. The I/O Supervisor side on Windows 95, 98 and ME
uses a 64 KiB ceiling by default. Windows NT 3.1 to 4.0 takes the same policy through the
storage driver. Restart the device to apply a different value.

The device's own key receives five `REG_DWORD` notes at each start; if the
key cannot open, no notes are written:

| Note | Meaning |
|---|---|
| `RdcUsbUasCommandBytes` | Effective command bytes after all bounds, including the 64 KiB engine limit for own-IOS |
| `RdcUsbUasCommandSource` | 1 bus, 2 unsupported bus, 3 malformed or refused policy, 4 failed request, 5 device limit. 0 means unasked. This records the policy result before the system and pipe limits. |
| `RdcUsbUasCommandStatus` | The policy request's NTSTATUS, including timeout |
| `RdcUsbUasDeviceLimit` | Raw device value, zero when absent or not four bytes |
| `RdcUsbUasDeviceLimitWhy` | 0 absent, 1 used, 2 wrong type or length, 3 outside the range, 4 no valid bus answer |


## Advanced field diagnosis

Use these settings only for A/B diagnosis. The hardware key
for a 174C:5106 bridge on Windows 98 and ME is
`HKLM\Enum\USB\VID_174C&PID_5106\<instance>`. On Windows 2000 and later
it is `HKLM\SYSTEM\CurrentControlSet\Enum\USB\VID_174C&PID_5106\<instance>\Device Parameters`.
Select the instance bound to `rdcuas.sys` for a per-drive override.
For machine-wide settings, put the values directly under
`HKLM\SYSTEM\CurrentControlSet\Services\RdcUsb`, alongside
`RdcUsbForceBulkOnly`. Use `REG_DWORD` or a four-byte little-endian
`REG_BINARY` value in either key.

The driver checks the hardware key first for each switch. A present
zero selects standard behavior and takes precedence over the machine
value. A present value of the wrong type or length selects the built-in
default. An absent value falls back to the machine key. The INF supplies
64 for MaxRequestKB and zero for the other switches, preserving existing
values. To use the machine
setting on a drive installed with an older INF, delete any corresponding
per-drive value, including an old zero. Unplug and reconnect the drive
after each change.

| Value | Effect |
|---|---|
| `RdcUsbUasMaxCommands` | A positive value caps the number of normal commands in flight at the lower of the requested and negotiated depths. Use 1 for depth one with rotating tags. Recovery retains task-management capacity. |
| `RdcUsbUasFixedTag` | 1 uses tag 1 for every normal command and stream 1 on the streamed status and data pipes. This forces depth one if the requested depth is anything other than 1. Task management uses a separate tag. Values other than 1 keep rotation. |
| `RdcUsbUasMaxPieceKB` | Caps the size of each own-IOS disk command in KiB. Zero uses the effective request limit. A nonzero value is clamped to 4 through 64 and rounded down to a multiple of 4 KiB. The IOS splitter keeps pieces block-aligned. |
| `RdcUsbUasMaxRequestKB` | Sets the own-IOS disk request ceiling on Windows 98 and ME with NTKERN. Accepted values are 64, 128, 256, 512 and 1024 KiB. The default and every other value select 64 KiB. The device key overrides the machine key. The effective size is limited by the controller, device, data pipes and IOS reserve. |

The startup log labels the command, tag and piece values as hardware
key, machine key or built-in default. It shows the requested command
cap and effective depth in hexadecimal, whether fixed tag forced depth
one, and the piece setting and its effective ceiling in KiB. The native
IOS log shows the nonzero request value, its normalized setting and the
engine limit. The
`RdcUsbUasCommandBytes` note reports the final byte limit after pipe and
policy bounds.


## Own-IOS performance snapshots

On Windows 98 and ME, the x86 own-IOS images can publish cumulative
counters in the registry. After a test, leave the drive idle for about
two seconds before exporting its key in Registry Editor.

- `HKLM\SYSTEM\CurrentControlSet\Services\RdcUsb\UasPerf\Uas` for `rdcuas.sys`
- `HKLM\SYSTEM\CurrentControlSet\Services\RdcUsb\UasPerf\Storage` for `rdcumsc.sys`

The key contains a DWORD schema version, a DWORD sequence number, and
numbered text lines. A zero sequence means a snapshot is being written.
For a programmatic read, accept the lines when the same nonzero sequence
appears before and after the read. The driver log carries the same lines.
Send the USB Tree report alongside the snapshot when reporting speeds.

Collection is off by default. A missing or unreadable value also leaves
it off. The drivers do no performance counting, timing, heartbeat or
snapshot publication while it is off. Existing snapshots stay in the
registry.

Set the machine-wide `RdcUsbUasPerf` DWORD to 1 directly under
`HKLM\SYSTEM\CurrentControlSet\Services\RdcUsb` and restart Windows
to enable collection. The driver also accepts a four-byte binary value.
Every install section of the UAS, mapper lab, storage and Realtek card
reader installation files overwrites the switch with binary zero,
including on update from a test kit that set it to 1: the Windows 98
and ME sections of all four, and the Windows 2000 and later (NT x86 and
x64) sections of rdcuas.inf and rdcuasmp.inf. To keep collection on, set
the value to 1 again after each install or update and restart Windows.

## Limits

- A command's CDB is 1 to 16 bytes. A COMMAND information unit is 32 bytes with a CDB of up to 16, and sense data may be up to 252 bytes.
- The driver starts with a 64 KiB command size and keeps it if it receives no valid policy answer. The class driver is told the effective size and commands above it are refused. By default, the I/O Supervisor splits block I/O at 64 KiB or less.
- When the drive is unplugged, the driver ends the units' requests as a device that is gone (NO_DEVICE) and closes the units. A request whose transfer the controller kept stays pending, with its buffer, until the end of the run.
- A drive that answers ATA PASS-THROUGH with INVALID COMMAND OPERATION CODE has that refusal replayed for its unit, with no contact with the drive, until the unit is opened again (its device stopped and started).

## Pass-through and SMART

On Windows 2000 and later a unit's device takes a program's `IOCTL_SCSI_PASS_THROUGH`, `IOCTL_SCSI_PASS_THROUGH_DIRECT`, `IOCTL_ATA_PASS_THROUGH` and `IOCTL_ATA_PASS_THROUGH_DIRECT`, and the SMART requests the disk class driver sends as `IOCTL_SCSI_MINIPORT` (signature `SCSIDISK`): SMART's version, IDENTIFY DEVICE, reading the attributes, the thresholds and the logs, enabling and disabling SMART, the status, the autosave, the attributes saved and the off-line tests. SMART's version is answered by the driver itself. Each of the others is sent to the drive as a command of the unit, an ATA command as an ATA PASS-THROUGH (16) command, and its answer, the drive's ATA registers among it, is written back into the program's buffer. A 32-bit program's request is read in its own layout on 64-bit Windows.

- The direct forms are taken at the program's own call (in its thread, at passive level); the driver locks the program's buffer for the command.
- A command and its data are bounded by the drive's largest command (see "Limits"); a request for more is refused. A command that addresses other targets (COPY, COMPARE, COPY AND VERIFY, and every service action of 83h) is refused.
- A unit's device has a name of its own, `\Device\RdcuUas` followed by a number, and an open of any name below it is checked against that device's security, as is the class driver's own. Where no name can be made the device is made with none, and the driver says so in its log.
- For a drive set `RdcUsbUasNoAtaPassThrough` 1, see "The drive's own settings".

## The INF and the enumerator

The installation file is `rdcuas.inf`; it binds `USB\Class_08&SubClass_06&Prot_62` and installs `rdcuas.sys`. On Windows 2000 and later it installs the kernel service `rdcuas` at demand start. The devices made for the logical units are under the enumerator `RDCUUAS`.

On Windows 98 SE and ME a second installation file, `rdcuasio.inf`, of class Storage, binds the units' child devices: a disk's child to the I/O Supervisor with the port driver file `RDCUASIO.PDR`, copied to the system's `IOSUBSYS` folder; a CD or DVD drive's child is installed with no driver.

See [README.md](README.md) for the other user documents.
