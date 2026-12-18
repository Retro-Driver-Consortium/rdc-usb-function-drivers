# 0091. NT 3.50 and NT 3.1 take the inbox SCSI disk class for the late load

## Evidence and scope

Guest readings on the older systems found that a USB stick which starts
after the system gets no drive letter on NT 3.50 and NT 3.1 under rdc-winwdm's
`WDMHOST.SYS`, while NT 3.51 and NT 4.0 do. The guest logs read
`rdcumsnp: unsupported NT version for disk class load: 3.50` and `...: 3.1`.
The binary reading is in rdc-winwdm's records. NT 3.50's
`SCSIDISK.SYS` is the same as NT 3.51's in the part that matters. It probes
`\Device\ScsiPort0`, 1, ... in `DriverEntry` only, registers no
reinitialization routine and reruns its own `DriverEntry` when a class disk
receives `IOCTL_DISK_FIND_NEW_DEVICES`. So the late discovery on 3.51 is not a
`SCSIDISK` difference. The difference was in `rdcumsc.sys`: `NtLoadDiskClass`
chose the class service by the `CurrentVersion` string and knew only `4.0` and
`3.51`.

The changes are in the late disk class load and partition refresh
in `src/basic/storage/rdcumsnp.c`. See design record 0029, section 11.3.

## Change

`NtLoadDiskClass` selects the `Scsidisk` service descriptor for the exact
strings `3.51`, `3.5`, `3.50`, `3.1` and `3.10`, and the `Disk` service for
`4.0` as before. Every other value is still refused with the same
diagnostic, once per port. The order is unchanged: the rescan of an existing
class disk first; only with no class device the native load; on `C000010E`
(image already loaded) with no class device found, the existing alias
descriptor. The Start and Type checks, the disk-presence recheck, the passive
scan thread and the ownership and Partition0 checks are unchanged.

## NT 3.1 partition number

NT 3.1's Scsidisk can create Partition1 during the initial class load
and return a zero PartitionNumber for it in IOCTL_DISK_GET_PARTITION_INFO.
The layout also reports zero for the matching extent. A later
IOCTL_DISK_FIND_NEW_DEVICES can return C0000010, and the port still checks
for letters on disks found after the load.

The version table sets the allowance for the exact strings 3.1 and 3.10.
The port clears it when it initializes its scan state. With the allowance
set, a zero reply can use the ordinal of the opened partition only when
the disk's owner is Scsidisk. The partition must exist and share the
disk's driver object. The reply must have the expected size and match
the layout's recognized partition type, starting offset and length.
Any nonzero reply must still match the opened ordinal.

The host cases exercise both NT 3.1 strings after a successful class
load and a refused rescan. They also cover a missing partition, a
foreign partition owner, mismatched offsets and lengths, a wrong
nonzero ordinal, a disk owned by Disk on NT 3.1, and zero replies on
NT 3.50, 3.51 and 4.0.

## NT 3.1 mounted partition on replug

A single NT 3.1 emulator reading found that the same stick lost its
letter on replug. The numbered partition still opened. On NT 3.1,
`NTOSKRNL.EXE`'s IoGetRelatedDeviceObject (RVA 0x16D16) can return the
mounted VPB's volume device even though the raw partition file object
still names the Scsidisk device. Fastfat's handler (RVA 0x666A)
rejects IOCTL_DISK_GET_PARTITION_INFO with STATUS_INVALID_PARAMETER.
Scsidisk's handler (RVA 0x0880) answers that control for the existing
numbered partition. The failure used to stop the refresh before the
zero-ordinal allowance could use the reply.

The refresh sends this control to the file object's Scsidisk partition
device when the same-owner check passes, the NT 3.1 zero-ordinal allowance
is active, the file name is empty, and the related device is a disk
filesystem. The file reference stays held through the query. The refresh
leaves DO_VERIFY_VOLUME and the extent checks in place. A failed control
logs its dispatch device type and status once for that partition probe.

For this partitioned disk the rescan, SCSI address and drive layout
controls use the whole disk at Partition0, so Partition1's mounted VPB
does not affect their routing. The letter open checks the file object's
owner and name and sends no device control.

The host model removes the first letter, then reopens the numbered
partition with a mounted VPB. It checks letter reuse on 3.1 and 3.10,
rejection of a wrong length and an absent partition, the filesystem
failure and its diagnostic on 3.50, and preservation of DO_VERIFY_VOLUME.
Two altered copies exercise the missing redirect and the version gate.

## NT 3.1 geometry before the layout

A later NT 3.1 replug failed before this change: Scsidisk answered
`IOCTL_DISK_GET_DRIVE_LAYOUT` on `Harddisk1\Partition0` with
`STATUS_INVALID_PARAMETER` (C000000D) and zero bytes. `NtReadLetters` now
sends `IOCTL_DISK_GET_DRIVE_GEOMETRY` before the layout when `NtScsidisk31`
is set. If that refresh fails, the scan logs the error and still tries
the layout once it confirms the same medium is present. The Disk
placeholder path still requires a successful refresh.

The CurrentVersion read sets `NtScsidisk31` for 3.1 and 3.10 whether the
first disk scan finds an existing class disk or must load the class.
With a class disk already present and the Software hive missing, the
scan defers the letter pass and uses the same 2-second retry (30 seconds
after 120 seconds), cancelled when the last disk unit leaves. Each retry
of that wait sends `IOCTL_DISK_FIND_NEW_DEVICES` to the first class disk
again, which may be a native disk; no guest has read the effect of these
repeated rescans during a Start=1 boot. Other
version errors keep their once-per-port diagnostics and the letter
pass proceeds without the NT 3.1 allowance.

In a single NT 3.1 emulator reading with the change, the geometry control
issued a READ CAPACITY SRB, the layout read succeeded, and D: returned
after the stick was pulled and replugged. The readings are `nt31replug-nt31-late-d1b` and, on the final image
(`rdcumsc.sys` `d57df2853dfc0b59d23b2775636117d069bdc34272b9d7bb9d47bb0ec1930335`,
`WDMHOST.SYS` `e3e0b49a9b5369b1f339ed768cf8268ca8cfd040b88466de2303e045f329dfbb`),
`nt31replug-nt31-early-f2` and `nt31replug-nt31-late-f2`; the other systems' rows are
listed in `docs/testing/storage-nt-side.md`. The host model checks first
attachment and replug with the geometry refresh and checks that later NT
versions skip it for Scsidisk without a placeholder. It also covers
an existing class disk on 3.1, 3.10, 3.50, 3.51 and 4.0, the hive retry
with an existing disk, and a failed NT 3.1 refresh followed by a
successful layout and letter assignment.

## Imports

`ZwLoadDriver` is an import of `rdcumsc.sys`; `ZwCreateSymbolicLinkObject`,
`ZwOpenSymbolicLinkObject` and `ZwMakeTemporaryObject` are resolved at run
time. rdc-usb-windows' NT export inventory lists all four in its NT 3.1
columns. That is a reading of tables, not of a guest.

## Tests

`tests/host/rdcumsnt.c` selects each accepted string and reaches the same load
path as `3.51`, and refuses `3.2`, `3.510`, `3.`, `4.00` and `5.0`; two
altered copies of the gate are caught.

## Read

Emulator readings, single, on QEMU under rdc-winwdm's `WDMHOST.SYS`, with the
xHCI stick case; both changes in the image, read in
`docs/testing/storage-nt-side.md`, "Guest readings on NT 3.50 and NT 3.1". NT
3.50 and NT 3.1 each end with a drive letter, a read and a write; NT 3.51 and
NT 4.0 are unchanged. The 0.1.3.0-era image readings of the replug and the
mounted-partition change (ntusbgap `1c219b04`, merged via the 0.1.3.0 squash
`1fc207f2`) are in the same record, "NT 3.1 mounted partition replug guest
readings": NT 3.1 gets its letter back after the replug, NT 3.50, 3.51 and
4.0 are unchanged, and on NT 3.1 a second stick, two LUNs and controller
restarts were read as well. A native SCSI disk beside the stick is not read
on either system. Boot-start with the stick present stays the fallback for
NT 3.50 and NT 3.1.
