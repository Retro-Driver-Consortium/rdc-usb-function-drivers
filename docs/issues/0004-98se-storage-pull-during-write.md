# Issue 0004. Windows 98 SE faults when a USB storage device is unplugged during a write

**Status** OPEN on Windows 98 SE with RDC USB storage
(`rdcumsc.sys`). Let copies finish, then select the device in the USB Tree
window and choose Action > Safely Remove, or run
`RDCUTR32 /eject "id=<instance id>"` with the id from `RDCUTR32 /devices`.
Wait until the drive letter is gone, then unplug. A fix is planned for a later
function-driver release.

## Observations

- On Windows 98 SE, a USB stick served by `rdcumsc.sys`
  and `rdcumsio.pdr` was pulled during a large copy. Windows showed Disk
  Write Error, then a fatal exception 0E in `IOS(01)+146E` from
  `VFAT(01)+9F4B`; other runs showed an exception in VMM or a black screen
  with an hourglass. The guest did not recover. Data on the stick can be
  lost or the file system damaged.
- Windows 98 SE writes some data after a copy appears to
  finish (VFAT's lazy writer). A pull soon after a copy may carry the same
  risk; that case was not read.

## What the current drivers do

On Windows 98 SE without NUSB, the installer offers RDC
USB storage for mass storage class devices. On removal the driver holds
the I/O Supervisor's teardown until no file is open on the drive
([record 0084](../design/0084-ios-surprise-removal.md)); the fault still
occurs with that hold. The Windows 98 SE storage code of the public
release (FD 0.1.5.0, bundled by rdc-usb-windows 0.1.6.0) differs from the
build that faulted by one line of power handling, so the public release is
likely affected.

## Cause (not proven)

[Record 0084](../design/0084-ios-surprise-removal.md)
traces the fault to the I/O Supervisor freeing the volume's request packet
while VFAT still holds it and later uses it to retry writes.

## Other drivers read

This issue covers `rdcumsc.sys`; with NUSB, NUSB's
storage driver serves the stick instead. xHCI98's readings of mid-copy
pulls on Windows 98 SE with NUSB 3.3's `USBSTOR` also recorded an IOS exception, at
`IOS(01)+156B`; xHCI98 attributed it to Windows 98's own I/O Supervisor
and left it open (record 0084, section 1). So NUSB's storage is not known
to be safe in this case either.

## `rdcumsc`

Windows ME normally binds a mass storage stick to its
own `USBSTOR`, not to `rdcumsc.sys`; an installed system offers the driver
there only for the Realtek card readers. In emulator readings on Windows
ME, a pull during a large copy hung the system both with `USBSTOR` and
with a control that put the stick on `rdcumsc.sys`: that is
rdc-usb-windows issue 0076, in Windows ME's own removal path. One of three
experimental removal variants of this driver tried in that work ended in
exception 0E in `IOS(01)+186E`. The readings above used a USB stick; card
readers were not part of them.

## Rig finding

The Windows 98 SE pulls read were during a large copy.
A pull after the copy appeared to finish was outside those readings.
