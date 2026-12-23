# The storage upper side on Windows NT 3.1 to 4.0, on the build host

## Initial host readings (history)

These host-only readings for design record 0029, section 11 (task 5.2)
describe the sources at `c49ef61`. The hashes are for the working
files' bytes (CRLF). Later readings follow below.

| File | SHA-256 |
|---|---|
| `src/basic/storage/rdcumsnp.c` | `6cd3d55d80860a7771fa1e11927da3c78cd746505fb38c68dec492afaccc49ca` |
| `src/basic/storage/rdcumsnp.h` | `24361d43a0951cbee42064477e37f89e8ad429038d166756ae9a2ad81ee93487` |
| `src/basic/storage/rdcumsns.c` | `09f2b239146d953de7278cc0c0471e9f553d1292b6d86ebd5e274571696d1b88` |
| `src/basic/storage/rdcumswd.c` | `6831229099903ebe1e910f3b787750af8b7542e7d9bfbf665f584055836896ff` |
| `src/basic/storage/rdcumswd.h` | `36d47df11036adb8051f2f29c23dc93ddef03258a5b78c52a5137660461ca01a` |
| `tests/host/rdcumsnt.c` | `8efcc7066ee2eca3d5239cddacf610eb9336f6406f45f0c044e349c916f2bca3` |
| `tests/host/msntk/ntddk.h` | `338e5951c621f6d3139fa024d48e801808a4c1a0dff38bfa262591eaa6efc3a6` |
| `tests/host/msntk/srb.h` | `6ae0b660c56a799081317c77b9047af79efd79088482c306707b6f70e6042243` |
| `tests/host/msntk/ntddscsi.h` | `d7f4d6e780f7ee3dbe3a3d2605e864476a45a4a9aeee20109caabcbb2e232032` |
| `tests/host/rdcumswt.c` | `69bb3c2b3893d7b29892be687c58fcc19a3a956835fe577d72b4ccc1ffb3ba6a` |
| `scripts/test-msnt.ps1` | `feefa300b8bdc48bb9fbab3edeb546093449a0bc8c483ccbb8f71e20f8ed0eb3` |
| `scripts/test-mswd.ps1` | `8dd724203d1d87c510cd1bfd90d6938d736094236e2c4046994966471b6ff363` |
| `scripts/build-msfe.ps1` | `a19c5736bde219c1f6c0c28bc8b93b2c6e34052e32d0629dfa5ced90a1d8dafe` |
| `scripts/imports/rdcumsc.imports` | `77e58e862826dc7329ce83afea0443438d66bd5be0454d298a926015cbd9fb86` |
| `scripts/imports/winwdm-surface.exports` | `51f80f86312d322ccd3e7866d0f8ffd86408a9fcc2e79092de97fe49b3610409` |

One run of each script, every leg built at the run, on a second build host with the same kits (MSVC 6.0, Open Watcom 2, the Windows 2000 DDK, the Windows 98 DDK's import libraries, WDK 7.1), rdc-usb-core at its pin for this branch, `ff006f8` (`rdcutypes.h`, and the interim seam's `usbnt.h`, which the slot layer includes):

| Run | Result |
|---|---|
| `scripts/test-msnt.ps1`, MSVC 6.0 x86, C `/W4 /WX /Za /Od` | 2714 checks, 0 failures |
| the same, C `/Za /O2` | 2714 checks, 0 failures |
| Open Watcom 2 `wcl386 -w3 -we -ox` | 2714 checks, 0 failures |
| altered copies of `rdcumsnp.c` (54), each built with MSVC 6.0 `/Za /Od` | 54 of 54 caught |
| `scripts/test-mswd.ps1`, MSVC 6.0 x86, `/Od` and `/O2`, and Open Watcom 2 | 744 checks, 0 failures, each |
| the same, WDK 7.1 amd64 (no NT side in an amd64 image, so its checks are not built there) | 678 checks, 0 failures |
| altered copies of `rdcumswd.c` and `rdcuclwm.c` | 53 of 53 caught |
| `scripts/test-msfe.ps1` (the SRB part, unchanged here), every leg | 68 checks, 0 failures; 30 of 30 caught |
| `scripts/build-msfe.ps1`, x86 (MSVC 6.0, the Windows 2000 DDK) | `rdcumsc.sys` 69,248 bytes, SHA-256 `be127cc9e3aba2e4950cd5dc79ab1c9974e45ffd214a97e54422fddd7e00947b`; its imports within `scripts/imports/rdcumsc.imports` (43 rows) and both Windows 98 lists, each declared by the Windows 98 DDK's import libraries, and each row in `winwdm-surface.exports` or the one name the script adds |
| the same, amd64 (WDK 7.1) | `rdcumsc.sys` 46,592 bytes, SHA-256 `fff6ebd5062198960365445b1673bd46cc80c9aa3ec62441693de8ae6339e508`; its imports within `rdcumsc.amd64.imports` |

What the checks of `rdcumsnt.c` read, by group: the side's beginning (the port device, its link, the slots, the thread) and each of its failures, the port's name taken past names in use; the class table (the unit core's entries with the side's around them); the port device's opens, closes, cleanups and other requests, and a request on another device left untouched; each SRB function and the refusals of a bad path, target or logical unit; SRBs to empty slots and to units through the slot layer and the SRB part, with data in and out, data outside its MDL, an MDL that cannot be mapped, sense copied as far as the SRB's buffer, statuses and the bytes moved; the inquiry data into too small a buffer and above `PASSIVE_LEVEL`, then from a snapshot, the slots frozen (an empty slot's placeholder answering after it, and ending a minute later); the capabilities, the address, a rescan; the pass-through and its ranges, offsets that would wrap a sum, data inside the structure, a sense written over its fields, data in past the input with the output's other bytes cleared, data out past the input and a sense past the output refused, data of no direction, above `PASSIVE_LEVEL`; units arriving, their slots filled and their partitions counted, their media work made on their executors, a call carried to an instance's executor and one made directly, the work entry that made it asking to be called again; a notice from the core's own Work passed on under the work entry's hold; a medium's change marking the class drivers' mounted volumes, a class device gone and a device of another type left alone; the detach; a notice outside an attach, a detach or a carried call; a unit no instance holds; an allocation that fails, and no memory left over; no spin lock held across a wait.

The altered copies of `rdcumsnp.c` each change one rule: a call always made directly, carried with no wake, the work entry not serving a carried call, not asking to be called again after one, or running the core's Work without the instance's hold marked, a carried call made without the hold marked; an attach or a detach not holding the slot layer, an attach or a detach not ending the slot layer's, a record kept after a detach or a failed attach; the inquiry not freezing, freezing above `PASSIVE_LEVEL`, its claimed flags and its next offsets; the port's first name only, its initializing flag, its direct I/O, the link's colon, the port and the link kept after the thread fails; an SRB's target bound and logical unit, a claim of a slot claimed, a claim that gives no device, a release that keeps the claim, flush refused, the plan's answer ignored, data past its MDL, an MDL that cannot be mapped answered as bad data, the sense length and the sense copy, the information, the IRP not marked pending, a gone slot answered as an error; the pass-through's ranges by a sum, data in the structure's header, data out held to the output, the sense held to the larger length, the output not cleared, its length read from the buffer after the command, data of no direction taken, any level taken; a medium's change not marking, a dead class device treated as alive, a class device of any type, an open refused, another device's request taken; a notice outside its entries not holding, a unit not kept, the work entry not wrapped, the device's number lost, a unit no instance holds not answered as gone or its request answered as a success. The eleven new altered copies of `rdcumswd.c`: the side not asked by Plug and Play, power, the pass-down and the refusal, power started before the side is asked, the side's answer ignored, its class table ignored, the NT side not chosen, not begun, its failure ignored, the image not pinned.

Earlier runs: builds with gcc under WSL while writing (`-m32`, C89, `-Wall -Wextra -Werror`, with AddressSanitizer and UndefinedBehaviorSanitizer), and the altered copies there, not kept as readings; then on the second build host at `7ad713e`: `test-msnt.ps1` both MSVC 6.0 legs and Open Watcom 2 at 2464 checks, 0 failures, and 44 of 49 altered copies caught, five not built (`claim-no-device`, `other-device-taken`, a parameter left unused; `media-dead-device`, `work-unwrapped`, a function left unused; `device-number-lost`, a variable left unused; each refused by `/W4 /WX`); `test-mswd.ps1` 744 checks (678 on amd64), 0 failures, 52 of 53 caught, `side-refuse-unasked` not built for the same reason; the six were rewritten so that each keeps a reference to what it no longer uses, and at `8136714` the same counts, 49 of 49 and 53 of 53 caught. The inquiry's freeze was then moved from a flag read at the side's next turn to the inquiry itself with the slot layer held (record 0029, section 11.5), one altered copy rewritten and one replaced; at `0e417ed` the three legs at 2418 checks, 0 failures (against 2464: each turn no longer takes the queue's lock, and the test's kernel counts a check at each lock released; inferred from the test's `KeReleaseSpinLock`, not counted), 49 of 49 caught, `test-mswd.ps1` as above. After an independent review: a notice is passed on under the hold its instance's executor marks, not under `NtRunner` (record 0029, section 11.2); the claims are kept under a lock; the pass-through holds each range to its side of the buffer and clears the output past the input (11.6); checks were added for the pass-through's two sides, altered copies for each change, and `carry-runner-unset` was removed (with one thread, a nested call carried to its own executor is made by the kernel's wait all the same, so the test cannot tell it); at `1c7fd05` the three legs at 2548 checks, 0 failures, 52 of 52 caught, `test-mswd.ps1` as above. After a second review: the core's own Work is run with the gate taken and the instance's hold marked, a call given to the work entry made alone first (record 0029, section 11.2), with a check of a notice from the core's Work and of the work entry's answer and two more altered copies; the run above is the next. The x86 image was 69,024 bytes at `8136714`, 68,928 at `0e417ed` and 69,152 at `1c7fd05`; the images' SHA-256 differ from run to run with the same sources (inferred: the linker's time stamp; not read). Logs of the runs are kept with the task, outside the repository.

**Outside the host suites:** two threads at once (the detach's wait for the gate while a call is carried, the side's thread itself); the real unit core and WDM host under the side (their own suites, `docs/testing/storage-*.md` and the URB adapter's); NT's `disk.sys` and `cdrom.sys`, and so whether they find a port whose number is past the configuration's count (record 0029, section 11.3); `WDMHOST.SYS` loading the image. The guest attachment reading is recorded below.

The reader wrapper of record 0022, section 15, question 1230 was read by `scripts/test-msnt.ps1`: MSVC 6.0 C `/Od` and `/O2` and Open Watcom 2 each 2,821 checks, 0 failures, and 60 of 60 altered copies caught. Storage and reader entries run under the slot layer gate, the reader's notices and carried call keep their hold, its other table entries are preserved, and an unknown table is returned unchanged. The front end's companion reading is 1,456 checks per x86 leg, 1,248 on amd64, 0 failures, 81 of 81 altered copies caught, with side and port driver source checks catching 7 of 7 and 5 of 5. No available leg was skipped; the NT side is x86 only. The full binding readings are in [card-readers.md](card-readers.md#step-7-the-storage-front-end-binding); no guest was run.

## Hosted Windows NT 4.0 attachment

Windows NT 4.0, `WDMHOST.SYS`, an emulated xHCI controller and Bulk-Only
stick, the class rig's `nt --case msc-stick` (single emulator reading).
The rig installed and started the host and storage image after logon.
The image created its SCSI port, reported the LUN and started the USB
storage function. The guest reported `ST DRIVE none` and produced no
read or write comparison.

`WdSideFor` in `rdcumswd.c` selects the NT SCSI side under
`WDMHOST.SYS`. `NtBegin` in `rdcumsnp.c` makes the port when the
image loads, after the native disk class's boot scan in this case. The
rig's separate `msc-boot` case makes the port available at boot through
the boot provider (record 0029, section 11.3). IOS and `rdcumsio.pdr`
belong to the VMM side.

A separate emulator control used `msc-boot`, with the same controller and
storage images carried by `rdcuboot.sys` and both the provider and
`WDMHOST.SYS` staged as boot-start SCSI miniport services. The host's
entry line was recorded, with no boot-provider mappings or SCSI port.
The guest reported `ST DRIVE none` and `ST END`. This control did not
reach the storage driver's boot-start attachment.

The failed control stopped before storage DriverEntry. On a boot start,
NT 4.0 can enter the host before its loader record is filled. The host
with only the provider device name can stop in WhFindSystemModules
before any provider lookup (rdc-winwdm commit 628f219, record 0035,
section 5). The staged split-regression host had the provider name
and lacked the fallback marker. The failed control's full trace was
unavailable to identify its exact image. The rig now checks for the
module fallback on hosted NT 3.1, 3.5, 3.51 and 4.0 boot cases.

The later single boot-case emulator readings passed 12 of 12 checks on
NT 4.0 on each of the four controllers (record 0056 and
nt-boot-controller-rig.md). They used WDMHOST.SYS from rdc-winwdm
82f3a17 and rdcuboot.sys from rdc-usb-windows aa9f0a9a. In the xHCI
reading, the host found the kernel and HAL with no loader record,
loaded both images from the provider and created SCSI port 2. The
guest reported ST DRIVE D ok, ST READ ok and ST WRITE ok.

The host rig self-test passed 6,254 checks, including rejection of a
provider-capable host without the module fallback and acceptance of a
host carrying it. The storage evaluator passed 1,612 assertions and
caught 72 of 72 altered copies. A guest reading of msc-boot with the
matched split-regression images and the boot-capable host is owed,
followed by the fault and unplug cases with a working initial compare.

### Late discovery through the disk class

The host counts in this section and the next four sections are from
earlier revisions of the late discovery and writeback paths.

The NT side's host suite passed 5,451 checks on each x86 leg (MSVC 6.0
unoptimized and optimized, and Open Watcom 2). It caught all 95 altered
copies. The fake kernel read the host service's Start, a disk notice
during side-thread creation, and retries after an unready slot, a missing
class disk, and thread and IRP allocation failures. A change during a
failed lookup queued another attempt. A mixed disk set exercised the
Atdisk skip, Scsidisk ownership behind a filter and the release of a
surplus file reference. Native calls ran on the rescan thread with the
gate and spin locks free. The fake disk asked the port for inquiry data
in flight and checked the file object and its reference through
completion. Pulls before lookup, during lookup and during the request
were read.

The storage front end passed 4,112 checks on each of the three x86
legs and 1,248 on amd64, with 93 of 93 altered copies caught. The I/O
Supervisor side and port driver source checks caught 7 of 7 and 5 of 5.
The shipping, trace, IOS probe and read-only probe builds each produced
the x86 and amd64 storage image and the x86 port driver. The Windows 98 first
and Second Edition and WINWDM import checks passed.

The class rig self-test passed 6,262 checks with no failures. All three
added rig altered copies were caught. The storage evaluator passed
1,626 assertions and caught 77 of 77 altered copies. On NT 3.51 and
4.0, msc-stick and the on-demand combo legs require one successful
rescan after the slot is announced, a drive letter and both file
compares. The msc-boot and xHCI combo legs require the boot-provider
mappings and file compares, with no explicit rescan. All hosted NT
boot cases require the host's system-module fallback.

Guest readings are owed on NT 3.51 and 4.0 with matched host, provider,
controller and storage images. Read the host key and Start, the class
request and drive letter on a system with an existing SCSI class disk,
and the outcome on an IDE-only system. The latter may have no class
device to receive the request. Read boot discovery and then the fault
and unplug legs after an initial compare. No guest was started for
these readings.

### Notices during the late disk scan

The NT side passed 6,417 checks on each of the three x86 legs and
caught all 101 altered copies. The fake disk completed a pending
request after a slot arrival and two change notices. The slot thread
could start the follow-up only after the request completed. More
notices during that follow-up left the count at two requests. The
tests also read the distinct non-DWORD Start diagnostic, the skipped
Atdisk owner's name, and quiet retries after a failed lookup, thread
creation or request allocation.

The storage front end passed 4,112 checks on each x86 leg and 1,248 on
amd64, catching 93 of 93 altered copies and 7 of 7 and 5 of 5 in the
I/O Supervisor source checks. The shipping and trace builds each
produced both storage images and the x86 port driver. The Windows 98
and WINWDM import checks passed.

The class rig self-test passed 6,273 checks. The storage evaluator
passed 1,635 assertions and caught 79 of 79 altered copies. Setup
also prepared a separate copy of the installed NT 4.0 FAT16 base.
It read back Atdisk Start 0, Atapi Start 4 and Disk Start 0 in the
selected control set. The base hash stayed the same. The package
check accepted five staged files, and the eight-file floppy carried
the insertion request in its guest command file.

At this stage the IDE-only case could establish the Atdisk baseline
and the absence of a class target. The letter and file compares were
owed after adding native class loading.

### Native class loading and late DOS letters

A single NT 4.0 xHCI emulator reading with the IDE disk under Atapi and
Disk recorded a successful disk rescan for SCSI port 2 and the appearance
of Harddisk1 Partition0. The batch still reported ST DRIVE none. The
native class had made the disk device after the system's boot letter
assignment. The hosted port now asks for each newly found disk's address
and partition layout, assigns letters to its own recognized partitions,
and checks the partition before removing a letter. Disk Administrator
owns persistent assignments.

The IDE-only fixture was prepared from each installed FAT16 base and
both base hashes stayed unchanged. Each copy read back Atdisk Start 0,
Atapi Start 4, and the native class Start 0 with ErrorControl 0 and
ErrorMode 2. The class rig leaves the CD off because Atapi is disabled.
The evaluator requires the matching native class load and recheck, and the
newly discovered partition's letter and read and write compares.

The NT side passed 24,844 checks on each of its three x86 legs and
caught 123 of 123 altered copies. The storage front end passed 4,112
checks on each of its three x86 legs and 1,248 on amd64. It caught
93 of 93 altered copies and 7 of 7 and 5 of 5 in the I/O Supervisor
source checks. At this earlier stage, the class rig passed 6,276 checks
and the storage evaluator passed 1,686 assertions and caught 88 of 88
altered copies.

An x86 PE import audit compiled the changed NT side and linked it with
the unchanged storage objects. It confirmed the ZwLoadDriver import
by name and passed the two Windows 98 export lists and the WINWDM
surface checks. The unchanged amd64 image passed its import list.
The full storage image rebuilds are recorded below.

Both xHCI IDE-only guest readings are owed (NT 3.51 and NT 4.0,
`msc-ide-only`). They must show that Atdisk boots, setup gets past any
startup dialog, and the native class can initialize after the stick
arrives. Existing-class letter assignment, link cleanup on unplug and
replug, the boot route, and the fault case after an initial compare
also need guest readings. Windows 95 still owes shared-image binding
with WINWDM.386 and IOS attachment.

### Late scan diagnostics and whole-disk volumes

The NT side passed 44,894 checks on each of three x86 legs and caught
154 of 154 altered copies. The cases cover malformed registry replies,
a missing or unsupported version, and the already-loaded class without
a disk. Address and layout replies exercise status, lengths, the port,
path, target and LUN. The second target owns its letters independently
of target zero. Empty, untyped and FAT16 whole-disk layouts get a
Partition0 letter. A numbered partition must have a valid number and
type. The tests read media generation changes, link failures and
retries, and a notice delivered during cleanup.

The storage front end passed 4,112 checks on each of three x86 legs
and 1,248 on amd64, with 93 of 93 altered copies and 7 of 7 and 5 of 5
in the I/O Supervisor checks. The UAS core passed 3,076 checks per
compiler leg, catching 122 of 122 engine and 29 of 29 other altered
copies on each. Its front end passed 8,457 checks on each of three
x86 legs and 8,012 on amd64, with 223 of 223 altered copies caught.

The shipping, trace, IOS probe and read-only probe each built the x86
and amd64 storage images and the x86 port driver. The UAS images and
port driver also built. The storage x86 images passed both Windows 98
floors and the 57-name WINWDM check. A source checkout before the
ZwLoadDriver change was refused even with the export entry present.
The amd64 import lists and the UAS import checks passed. The import
check self-test passed all 14 cases.

The rig self-test passed 6,276 checks. The storage evaluator passed
1,684 assertions and caught 90 of 90 altered copies before the rescan
limit was added. That run allowed follow-ups after the slot was ready
and accepted a Partition0 letter. The text check passed all 1,195 files.

The first IDE-only guest reading must distinguish a successful class
recheck from an already-loaded image that publishes no SCSI class
disk. ErrorMode is set in the fixture, and its effect on NT 3.51 is
unread. A whole-disk stick's mount and file compares, repeated scans
and letter reuse on replug, and the other guest readings above remain
owed.

### Whole-disk layout checks and the rescan limit

The NT side passed 52,170 checks on each of three x86 legs and caught
164 of 164 altered copies. It read a zero-length CurrentVersion, valid
HUGE whole-disk entries, and single entries with a nonzero offset,
hidden sectors, a boot flag, or a length of zero or less. A two-entry
layout and a FAT12 entry with no valid partition number received no
Partition0 letter. A recognized, numbered FAT12 entry received
Partition1. A repeated foreign-port address was quiet at error level.

The storage front end passed 4,112 checks on each of three x86 legs and
1,248 on amd64. It caught 93 of 93 altered copies and 7 of 7 and 5 of 5
in the I/O Supervisor source checks. The class rig passed 6,276 checks.
The storage evaluator passed 1,688 assertions and caught 90 of 90
altered copies. It accepted eight successful rescans and refused nine
on each of NT 3.51 and 4.0. The IDE-only check accepts a Partition0
letter and leaves the exact partition number to the guest log.

The shipping, trace, IOS probe and read-only probe builds each produced
both storage images and the x86 port driver. The UAS build produced both
images and its x86 port driver. The import checks passed, including both
Windows 98 floors and the 57 WINWDM.386 names for storage. The WINWDM.386
check distinguished an older checkout carrying the export entry from a
source copy without commit history. The text check read all 1,195 files
and the lists check confirmed all 73 ticked tasks.

### Writeback at shutdown and provider-backed starts

The Windows NT 4.0 xHCI topology reading with Bulk-Only storage passed
the guest's file compares. The host's post-shutdown readback of RAND1.BIN
failed for both hub disks and the root disk. An earlier emulator
reading logged final FAT and directory writes failing after the host
halted the controller. The NT port also used to acknowledge flush and
shutdown SRBs as soon as they arrived, before any device cache command.

The NT port checks passed 52,905 checks on each of three x86 legs and
caught 171 of 171 altered copies. The checks covered a write queued
before the cache SRB and a write queued behind it, with the SRB sent at
dispatch level. A write sent after shutdown completion still reached the
unit. A failed flush failed its SRB and left a diagnostic. The address
tests counted a foreign-port query at error level and required an error
for each invalid address reply on the port under test.

The Bulk-Only model passed 717 checks per leg on four legs. Its
SYNCHRONIZE CACHE(10) had IMMED clear and no data phase. An unsupported
command completed successfully after REQUEST SENSE. An unanswered
status was cancelled within the transport bound and the next read
succeeded. The host-supplied transport checks passed 262 checks per
leg on two legs, including the same cache command, unsupported
response and timeout result.

The earlier provider-backed Start 3 guest mapped the storage image and
made SCSI port 2. There was no partition-table completion or drive
letter. Both services were already running at the demand command
and the provider log was absent. The host tests exercised the same
numbered control-set path with Start 3 and checked the class load
request, rescan and temporary letters on the model. The provider's later host request and
rescan, its log capture and identification of the early service starter
remain with rdc-usb-windows.

On a separate Start 0 guest reading, the second boot stopped before
the USB disk existed. The host lacked BootDiskWaitMs and ended its
tree wait at the quiet interval. The installed USB boot rig passed
217 checks, including the three hive wait values and refusal of a host
without the boot disk wait. The class rig passed 6,286 checks. The
storage evaluator passed 1,692 assertions and caught 91 of 91 altered
copies, including an IDE-only log with nine rescans.

The NT port checks with the fake kernel enforcing IRQL passed 69,967
checks on each of three x86 legs and caught 174 of 174 altered copies.
The dispatch-level cache request preserved IRQL. Altered copies that
waited in dispatch, dropped the cache failure diagnostic or logged a
lost device as an error failed the checks. With two logical units a
flush followed its unit's earlier write and the next unit's write
completed after the failed flush. A unit detached while its flush was
queued, and the request completed once with device-gone at the next
turn. The separate read-only probe leg passed 276 checks, including
immediate replies for both cache functions without a device command.

The front end passed 4,112 checks on each of three x86 legs and 1,248
on amd64, catching 93 of 93 altered copies for the front end and 7 of
7 and 5 of 5 for the two IOS files. The Bulk-Only model passed 718
checks on each of four legs and caught 12 of 12 altered copies.
Unplug at the cache command's status stage returned device-gone and
left no pending transfer. The shipping, storage trace, IOS probe and
read-only probe images built and passed their import checks on x86
and amd64.

The class and installed USB boot rigs refused a host with just the
BootDiskWaitMs key string. The accepted fixture also carried the
host's diagnostic for entering the wait. The staged host from the
split regression lacked both strings. The hosted USB boot conversion
supplies the 25,000 ms preset. The class rig passed 6,287 checks with
the NT package. The installed USB boot rig passed 217 checks and the
evaluator passed 1,692 assertions, catching 91 of 91 altered copies.

Guest readings are owed for both Start 0 boots, the provider-backed
late class claim and letter, and host readback after shutdown on all
three NT 4.0 USB disk paths. The last reading also needs WDMHOST to
keep the storage path running through the filesystem's final writes.


## IDE-only insertion request

The NT 3.51 and 4.0 emulator attempts logged the insertion request
with a trailing space on COM1. The host logged no QMP addition. On each
system the root hub reported zero children and the storage driver had
zero stacks.

The class rig replayed the recorded COM1 bytes on both systems. It
left the stick detached before the request, retried after a rejected
addition and accepted one addition on the first xHCI port. The batch
bypasses the request if the host fails to start. The NT 3.51 fixture
prepared from the installed base retained the Scsidisk boot entry and
used Atdisk with Atapi disabled.

The class rig passed 6,290 checks, with four Windows 95 media checks
skipped for missing package inputs. The storage evaluator passed 1,694
assertions and caught all 91 altered copies. Its IDE-only checks require
the padded COM1 request and the successful host plug line. Guest
readings of insertion, class load, the letter and file compares are
owed on both systems.

### FAT16 partition numbering after the late scan

In a single NT 4.0 xHCI emulator reading of `b90ebc87` with WDMHOST
started on demand, the stick was in slot 0 on SCSI port 2. All four
placeholders finished their partition-table reads. The native rescan
returned success and Harddisk1 through Harddisk4 appeared. Harddisk1
then reported no recognized partition and the batch reported
`ST DRIVE none`. The stick recipe gives a signed MBR with a type 06h
partition at LBA 63 and a FAT16 boot sector there. The native Disk
image's GET_DRIVE_LAYOUT path reads a fresh table but only reports
partition numbers for extents matching its existing devices (record
0029, section 11.3). The placeholder's first partition starts at
LBA 2048.

The host model read the empty slot's placeholder table and extended
chain, attached the stick, and returned its real extent with no
partition number. The late port asked Partition1 for its current extent
with GET_PARTITION_INFO and gave it a DOS letter. It refused an
incorrect start, length, partition number or owner, a short reply,
and a pull during the refresh. Pulling the lettered medium removed
the link. A cache request in the read-only probe still completed
immediately. The host-supplied transport model checked the unit's
cache-removal line at info and error log levels.

The NT port passed 88,116 checks on each of three x86 legs and 276 on
the read-only probe leg. It caught 181 of 181 altered copies,
including the missing refresh, acceptance of a wrong or short
partition reply, and a pending cache request in the probe. The storage
front end passed 4,112 checks on each of three x86 legs and 1,248 on
amd64, catching 93 of 93 altered copies plus 7 of 7 and 5 of 5 in
the IOS source checks. The host-supplied transport passed 269 checks
on each of two legs and caught the error-level cache-removal change
in a sweep that caught 50 of 50 altered copies.

The shipping, trace, IOS probe and read-only probe builds passed
their x86 and amd64 import checks. The import check's self-test passed
14 cases. The class rig passed 6,287 checks with the rebuilt trace
image in the NT package. The installed USB boot rig passed 217,
the setup rig passed 283, and the storage evaluator passed 1,692
assertions and caught 91 of 91 altered copies.

The NT 4.0 late xHCI guest still owes the assigned letter, file reads,
write and readback, and removal and replug with the rebuilt driver.
The corresponding NT 3.51 Scsidisk reading is also owed.

### IDE-only recovery after an already-loaded disk class image

A single NT 4.0 xHCI emulator reading reached the late insertion on
an IDE-only boot. The port was ScsiPort0. The scan skipped Harddisk0
owned by Atdisk, found no SCSI class disk and got C000010Eh from the
Disk service. There was still no SCSI class disk on the recheck.
The available NT 3.51 IDE-only reading ended before insertion.

The loader evidence and the temporary native image alias are in
record 0029, section 11.3. The NT host suite passed 106,080 checks on
each of three x86 legs and 276 checks on the read-only probe leg. It
caught all 195 altered copies. The fake loader exercised Disk and
Scsidisk, a disk appearing after the original load, aliased class
initialization, cleanup, path and key collisions, a customized native
service, and a pull before the second load. A single-entry FAT16
layout for Harddisk1 on slot 0 exercised the read-only partition
refresh. A mismatched type or a pull before the refresh gave no
letter, and a successful match stopped the numbered partition opens.

The storage front end passed 4,112 checks on each of three x86 legs
and 1,248 on amd64. It caught 93 altered copies and all 7 and 5 in the
I/O Supervisor checks. The x86 and amd64 storage and UAS images and
both x86 port drivers built. Both Windows 98 import floors, the
amd64 lists, and the 59-name WINWDM storage check passed. The import
self-test passed 14 cases. The added ZwCreateKey and ZwDeleteKey
imports are present in both native kernels and both WINWDM loaders.
The class rig passed 6,291 checks. The installed and setup USB boot
rigs passed 219 and 283 checks, respectively. The storage evaluator
passed 1,694 assertions and caught all 91 altered copies.

With the rebuilt images, NT 4.0 and 3.51 IDE-only emulator readings
still owe the post-logon insertion, native class discovery, assigned
letter, file read and write comparisons, and removal and replug.
The existing-class and provider-backed boot regression readings also
remain open. The stage preflight checks the inputs for these readings.

### An occupied slot at the first hosted rescan

A single Windows NT 4.0 xHCI emulator reading printed the stick's
arrival in slot 0 before Disk finished reading all four placeholder
tables. The rescan succeeded and Harddisk1 through Harddisk4 appeared,
but Disk reported no recognized partition on Harddisk1. The stick got
no drive letter. The placeholder path still served slot 0 after the
unit arrived, including the synthetic capacity and the MBR whose
first partition starts at LBA 2048. The stick's FAT16 partition starts
at LBA 63.

The host model attached the stick before the rescan. Disk's readiness,
capacity and MBR requests reached the unit in slot 0. The three empty
slots supplied synthetic capacity and MBRs. With C: occupied, the
layout gave Harddisk1 Partition1 the letter D:. Pulling the stick
removed that link. A later attachment replaced both a partly read and
a fully read placeholder. The host saw UNIT ATTENTION, completed a
read-only geometry refresh, and matched the numbered partition to the
new extent. A short geometry reply or a pull during the request left
the disk unlettered. Record 0029, section 11.3 describes the change.

The NT host check ran 145,693 checks on each of its three x86 legs
and 276 on the read-only probe leg, with 200 of 200 altered copies
caught. The WDM check ran 4,112 on each of three x86 legs and 1,248
on amd64, with 93 of 93 altered copies caught and the two IOS source
checks catching 7 of 7 and 5 of 5. A single NT 4.0 xHCI emulator
reading of the occupied-slot change (`d21e53a5`) rescanned the port,
found the stick at E: and passed both file comparisons. Later
arrival, NT 3.51 Scsidisk and boot provider readings remain owed.


### Following the IDE-only alias through a later arrival

One NT 4.0 xHCI emulator reading before alias retention loaded Disk.
The symbolic link was removed, and the loaded volatile service key
returned C0000121h on deletion. Harddisk1 through Harddisk4 appeared.
The stick received no letter with that image, which preceded the
occupied-slot change above. One NT 3.51 xHCI emulator reading reached
insertion and all alias setup calls succeeded, but the alias load
returned C000003Bh and no class disk appeared. Record 0029, section
11.3 gives the kernel evidence for the NT 3.51 ObjectName failure
and the retained alias paths.

The NT host check passed 168,697 checks on each of three x86 legs,
and 276 on the read-only probe leg. It caught all 215 altered copies.
The fake checks the NT 3.51 service-derived owner, the NT 4.0 explicit
owner, full and relative inbox paths and malformed values. It holds
a successfully loaded alias across repeated arrivals, makes the
first disk lookup fail, then exercises rescan and letter assignment
when the disk becomes accessible. Failed loads, key and link
collisions and cleanup failures remain retryable. Two pull points
check presence before setup and before loading. A new generation
blocks refresh or letter creation even when the slot is present,
and an unrecognized numbered partition receives no letter.

The WDM check passed 4,112 checks on each of three x86 legs and
1,248 on amd64. It caught all 93 altered copies and all 7 and 5 in
the two IOS source checks. The storage and UAS builds passed the
x86 Windows 98 import floors and the amd64 lists. The import check
passed 14 self-test cases. The rebuilt provider contains the staged
storage and xHCI images.

A single IDE-only NT 4.0 xHCI emulator reading with `d21e53a5` skipped
Atdisk's Harddisk0, loaded Disk through the alias and discovered
Harddisk1 through Harddisk4. The rescan request returned C000000Eh
after the class had discovered those disks. Harddisk1 Partition1
received D:, and the guest reported successful read and write
comparisons. The evaluator originally rejected the trailing space in
the guest's drive line. The host replay accepts that line and
rejects a letter for Atdisk's disk.

The empty-reader host model reserves partitions for an unready slot.
A card insertion during polling retires the placeholder and schedules
letter assignment. The host also checks a ready disk before placeholder
setup, pulls before and after real capacity is read, and alias collisions
through suffix 10. The NT check passed 191,187 checks on each of its
three x86 legs and 281 on the read-only probe, catching all 223 altered
copies. The WDM check passed 4,112 checks on three x86 legs and 1,248
on amd64, catching all 93 altered copies and the 7 and 5 IOS copies.
The evaluator passed 1,700 assertions and caught all 93 altered copies.

NT 3.51 still owes the alias load, disk discovery and file comparisons.
Both IDE-only guests owe removal and replug. The NT 4.0 on-demand
readings used the image before alias retention and the empty-reader
change. The rebuilt image still owes those readings, a card insertion
after an empty reader was scanned, and a provider boot. Host
preflights check the packages and fixture inputs.

## Shared-port inventory registration

`test-msnt.ps1` passed with MSVC 6.0 (both normal builds and the
read-only probe) and Open Watcom 2. It caught all 225 altered copies,
including a registration that always uses target zero and a withdrawal
that mistakenly publishes. Its fake WDMHOST cases
exercise the absent device, an old host that refuses the request,
and version 1 discovery. Two functions assign three distinct targets
on one port. Each detach withdraws only its own registrations. The
port retains its legacy address reply without the service. With the
service, it refuses the ambiguous port-level GET_ADDRESS. Native class
address replies need the guest readings in rdc-winwdm task 4.10-R.

### Ownership of a temporary DOS letter

The host model removed the original link after its partition went
away and after a different partition object appeared at the same
name. Cleanup preserved a replacement link even when it named the
same target. It also preserved a replacement during deletion,
retired an absent name quietly, and retried after a verification or
deletion failure. When another object type replaced the link, cleanup
retired its reference and left the replacement in place. A failed
reference rolled back the new link through its creation handle. When
rollback also failed, the scan logged both statuses and closed the
handle. After a failed export lookup, a later arrival retried lookup and
assigned letters. The model checked that files and link handles were
closed after each scan and that cleanup never opened a target.
The NT storage suite passed 212,814 checks on each of three x86 legs
and 281 checks in its read-only probe. All 235 altered copies were
caught, including those for failed rollback, discovery retry and
replacement by a different object type.

`scripts/test-msnl.ps1`, run by `scripts/test-msnt.ps1` after its legs,
compiled the native resolver with synthetic mapped PE32 images. All 34
checks passed and all nine altered copies were caught.
The checks covered headers, export directory and table bounds, names,
ordinals, forwarded entries, the imported anchor, and the page walk. A
decoy header with a different anchor was skipped. A real base on page
256 was accepted, and one page farther away was refused.

With the baseline executable, `scripts/check-msnl-kernels.py` checked
the following externally held `ntoskrnl.exe` samples. It verifies each
file's SHA-256, maps the file by section RVA, and compares the resolver's
addresses with independently read export RVAs, starting from the
production anchor ZwCreateFile. Each sample passed nine checks on the
build host, including the walk to the base with no fault, rejection of a
changed anchor, another name at the anchor and a changed DOS signature.

| Kernel | SHA-256 | Mapped bytes | ZwCreateFile RVA | Pages to header, counting it |
|---|---|---:|---:|---:|
| NT 3.1 | `3a73765d37b3254ae711a9043cdcd03ba1d22a3ca6b12737775224dbc99a305f` | 794624 | `0xf3e8` | 16 |
| NT 3.5 | `53fbab64fc65db823540bb6987ffeac0b869b09744739c94eb5cdd1ecf3eea58` | 778240 | `0x2a748` | 43 |
| NT 3.51 | `16a0f9e28f3e8fba93ff5383cb477667a0dc11b5726ca36805c5545836f20fe1` | 768896 | `0x1b268` | 28 |
| NT 4.0 | `50732823246e25e6165cc309aeb6291b062e3c7f2c5cffeb6ee7c21d3b5869af` | 868288 | `0x1920c` | 26 |

To repeat the kernel check, run `scripts/check-msnl-kernels.py` with
the baseline `rdcumslt.exe`, the four kernels in table order and
`--work` pointing to an existing scratch directory. It maps the
samples with the Python standard library alone.

The shipping x86 image passed the Windows 98 first and Second Edition
import floors and the WINWDM surface. The amd64 image passed its import
list. The rebuilt boot provider contains the new storage image and the
same xHCI image and boot keys as the hosted NT 4.0 package.

The NT 4.0 on-demand and IDE-only package preflights passed. Guest
readings on NT 3.51 and NT 4.0 still owe native export discovery,
letter removal after the target goes away or its name is reused,
preservation of a reassigned letter, and letter reuse after replug.

### Late class selection on NT 3.50 and NT 3.1

The NT storage host suite read Start and Type from Scsidisk and tried
one native load for each of the four added CurrentVersion values and
for 3.51. The unsupported values reported the version diagnostic
without reading the class service or trying a load. Each of the two
MSVC 6.0 legs and the Open Watcom leg passed 219849 checks. The read-only
probe passed 281 checks. All 237 storage altered copies were caught,
including the copies that exclude the four added values or accept
3.510. The native link resolver passed 34 checks and caught all nine
of its altered copies. Task 5.2-R still owes the late-start guest
readings on NT 3.50 and NT 3.1.

### NT 3.1 partition number

The host model loaded Scsidisk successfully for CurrentVersion 3.1
and 3.10 and returned C0000010 on rescan. In both cases the port
assigned C: to Harddisk1 Partition1 when the existing same-owner
partition reported zero and matched the unnumbered layout extent.
The host cases rejected an absent partition, a foreign partition
owner, mismatched offsets and lengths, and a wrong nonzero ordinal.
They also rejected a zero reply from Disk on NT 3.1 and zero replies
on NT 3.50, 3.51 and 4.0.

Both MSVC 6.0 builds and the Open Watcom build passed 245,658 checks
each. The read-only probe passed 281 checks. All 240 storage altered
copies were caught, including the copies that disable the zero
ordinal allowance, extend it to later versions, or extend it to
other class owners. The native link resolver passed 34 checks and
caught all nine of its altered copies.

### Guest readings on NT 3.50 and NT 3.1

Emulator readings, single (QEMU, one run per system), of the image built from
the branch head with both changes: `rdcumsc.sys` SHA-256
`c08542162391fc4bc132591ed9397c9982f0e1fd6e2a4f4aa4e362ca02f596a1`, 215,584
bytes, built by `scripts/build-msfe.ps1 -LogE9`. The host and its helpers are
the ones the earlier NT readings of rdc-winwdm used: `WDMHOST.SYS`
`d507f0d5ff64738047684c39cb16538ec9aeac3d093a289dc6ad8d40e2a93af4`,
`WINWDM.386` `7193c30154e0f111fd712f8edd2a5fb461becde3ace51f539bf9c49b7ccc5a3b`,
`HOSTCTL.EXE` `25cd2498fa34d0e1934202d9b3ad511173097490a028e5b9ed71a9ed96168e28`.
Case: the xHCI controller with a stick that starts after boot, the storage leg
(`ST DRIVE`, `ST READ`, `ST WRITE`). The jobs' logs carry the `PKG-SHA256` of
every staged file.

| System | Job | Class load | Partition | Letter | Storage leg |
|---|---|---|---|---|---|
| NT 3.50 | prep95nt-nt35-msc-r4 | `Scsidisk load status c000010e`, alias keys 00000000 | `Partition0 appeared after disk class load` | D: | ST DRIVE, READ, WRITE ok |
| NT 3.1 | prep95nt-nt31-msc-r4 | `Scsidisk load status 00000000` | `Partition0 appeared after disk class load` | D: (`DOS letter D: assigned to Harddisk1 Partition1`) | ST DRIVE, READ, WRITE ok |
| NT 3.51 | prep95nt-nt351-msc-r4 | `c000010e`, alias | appeared after disk class load | E: | ok |
| NT 4.0 | prep95nt-nt40-msc-r4 | rescan path | `Partition0 appeared after disk rescan` | E: | ok |

No run logged `unsupported NT version`. The first build (the version gate
alone, SHA-256 `e174f13321a340f1e8ad717b4d3f4a193c878d748e9f6a102e4294e5ac4b4289`)
read NT 3.50, NT 3.51 and NT 4.0 the same way and NT 3.1 without a letter: the
class loaded, the rescan answered `c0000010`, and `Harddisk1 has unnumbered
extents with no matching partition device` followed (jobs
prep95nt-nt31-msc-r2 and prep95nt-nt31-msc-r3, the second on another machine
with the same result); the second change answers that. Not read: a second
stick, a replug, two LUNs, a native SCSI disk on NT 3.1, and the older
systems with the packaged driver, since the class commit the packages pin does
not carry the changes yet.

### NT 3.1 mounted partition replug host tests

The host model assigned C: on the first attach, released it on removal,
and returned it on replug for both 3.1 and 3.10. On replug the open
returned the mounted disk filesystem device and kept the Scsidisk
partition in the file object. The control reached Scsidisk and matched
the extent. A wrong partition length or an absent partition left C:
free and reported the unmatched extent. On 3.50 the control reached the
filesystem, reported device type 8 and status C000000D, and left C:
free. The refresh preserved DO_VERIFY_VOLUME.

Each of the three x86 host builds passed 261,917 checks. The read-only
probe passed 281 checks. All 242 storage altered copies were caught,
including the copies that omit the mounted partition redirect and
allow it on every version. The native link resolver passed 34 checks
and caught all nine of its altered copies.

### NT 3.1 mounted partition replug guest readings

The mounted-partition change from ntusbgap (`1c219b04`) reached
`rdcumsnp.c` through the 0.1.3.0 squash (`1fc207f2`), in the hunk with
the "query on device type" diagnostic. The replug later failed on NT 3.1
with C000000D when the disk class read the drive layout on Partition0.
Reading geometry first fixed that failure in "NT 3.1 geometry before
the layout" below.

Emulator readings on QEMU under rdc-winwdm's `WDMHOST.SYS` (SHA-256
`686bceb0e533fd0a44a8bf93dcd1d0cec70be410e290bc3f6484b3478354700a`, rdc-winwdm
`dev` at `db916e98`), `rdcuxhci.sys` on `qemu-xhci`, of the image built from
the change with `scripts/build-msfe.ps1 -LogE9`: `rdcumsc.sys` SHA-256
`57ab2d438d7ba3681bf79969f193b680e18c7ce5b4bc7aaa3c8deaa748c11c8d`, 215,808
bytes, the same bytes in the rig's package on the three machines that ran the
jobs. Case: the class rig's `msc-replug` (the stick that starts after boot
read and written, pulled, put back on the same port, looked for again). The
records of these jobs are in rdc-winwdm's `docs/testing/nt-usb-gap-readings.md`.

| System | Job | Result |
|---|---|---|
| NT 3.1 | ntusbgap-nt31-replug-fix-r1, ntusbgap-nt31-replug-fix-r2 | `DOS letter D: assigned to Harddisk1 Partition1`, released at the removal, assigned again; `ST DRIVE2 D ok`, `ST REREAD ok`; every check passes in both |
| NT 3.50 | ntusbgap-nt35-replug-fix-r2 | `ST DRIVE2 D ok`, `ST REREAD ok`; every check passes |
| NT 3.51 | ntusbgap-nt351-replug-fix-r1 | `ST DRIVE2 E ok`, `ST REREAD ok`; every check passes |
| NT 4.0 | ntusbgap-nt40-replug-fix-r2 | `ST DRIVE2 E ok`, `ST REREAD ok`; every check passes |

With the image before the change (`606da12720407cc3ef8db3fb30d4a53b0d2000d5ff3e7c2dd804ec8209d8c171`,
the branch head before it) NT 3.1 gave no letter after the replug
(`ntusbgap-nt31-msc-replug-r2`: `ST DRIVE2 none` and
`Harddisk1 has unnumbered extents with no matching partition device`) while
NT 3.50, 3.51 and 4.0 passed. A multi-disk NT 3.1 reading with the change
(`ntusbgap-nt31-multi-fix-r1`: a stick on the xHCI, a two-LUN device on the
ICH9 EHCI, a late stick, a replug, an xHCI restart, an EHCI eject and
restart) gave every disk its letter back after each re-arrival; with the
earlier image none came back (`ntusbgap-nt31-multi-r2`). Each row is a single
reading but the NT 3.1 replug, read twice. The packaged driver (not the test
build that logs to port E9h) is not read.

### NT 3.1 geometry before the layout

A single NT 3.1 emulator reading used a stick plugged in after boot, then
pulled and replugged. On replug, Scsidisk returned
`STATUS_INVALID_PARAMETER` (C000000D) with zero bytes for
`IOCTL_DISK_GET_DRIVE_LAYOUT` on `Harddisk1\Partition0`, and the stick had
no drive letter. With `IOCTL_DISK_GET_DRIVE_GEOMETRY` sent first, a READ
CAPACITY SRB was observed, the layout read succeeded, and D: returned.

The failing reading is `fdnt3boot-nt31-late-w1b`; the reading with the change is
`nt31replug-nt31-late-d1b` (a diagnostic build). The image of the final change was read on
NT 3.1, 3.50, 3.51 and 4.0, each with the stick present at start (`early`) and plugged after
logon (`late`), a pull and a replug in every row (`nt31replug-nt31-early-f2`,
`nt31replug-nt31-late-f2`, and the same names for `nt35`, `nt351` and `nt40`). Each row is a
single emulator reading. Its `rdcumsc.sys` is
`d57df2853dfc0b59d23b2775636117d069bdc34272b9d7bb9d47bb0ec1930335` and its `WDMHOST.SYS`
`e3e0b49a9b5369b1f339ed768cf8268ca8cfd040b88466de2303e045f329dfbb`. No native SCSI disk
was beside the stick in any of them; the rig has no NT 3.1 SCSI adapter, so that case is
covered by the host model alone.

The host model used an existing native class disk on NT 3.1, 3.10,
3.50, 3.51 and 4.0. Only 3.1 and 3.10 sent the geometry control and
accepted a zero partition number. On 3.1 a failed geometry control
still let the layout assign a letter while the same medium remained.
With the Software hive missing, the letter pass waited through the
fast and slow retries and ran after the hive appeared. Removing the
last USB disk cancelled the wait with the native disk still present.

Both MSVC 6.0 builds and the Open Watcom build passed 366,703 checks
each. The read-only probe passed 295 checks. All 282 storage altered
copies were caught. The native link export resolver passed 49 checks
and caught all 15 of its altered copies.

### The disk class alias key by class (record 0098, section 5)

The alias key is made under `Services` for the NT 4.0 `Disk` alias and under
HARDWARE for the `Scsidisk` alias of NT 3.1 to 3.51. Before the change, an
NT 4.0 IDE-only emulator reading (single, `uwr-fd-msc-ide-only-nt40-r6`,
`rdcumsc.sys` `31e7f69df0ad00b1...`) got `disk class alias Disk result
c0000034` with the key under HARDWARE, and the stick got no letter.

The full build of the change (`b50ecd23`) passed. The NT host suite passed
366,729 checks on both MSVC 6.0 legs and the Open Watcom leg, and 295 on the
read-only probe. It caught all 283 of its altered copies, including
`class-alias-scsidisk-key-under-services` and
`class-alias-disk-key-under-hardware`. The x86 `rdcumsc.sys`
(`2b7b88070da1bbb0ed34a6a36597a2c15e182b0e7c4ffac6efc37e15a1979b8c`) has 72
imports, the same names as the image above (their import tables compared).

Emulator readings, single each, on QEMU's xHCI with that image under
rdc-winwdm's `WDMHOST.SYS` (`e3e0b49a9b5369b1...`) started on demand:

| System | Case | Class lookup | Letter | Files |
|---|---|---|---|---|
| NT 4.0 | IDE-only (`uwnt4disk-msc-ide-only-nt40-r1`) | `Disk load status c000010e`; alias key, values and link 00000000; `alias Disk result 00000000`, retained; Harddisk1 to 4 appeared | D: | read and write ok |
| NT 4.0 | stick, unchanged base (`uwnt4disk-msc-stick-nt40-r1`) | no alias line; Harddisk1 to 4 appeared after the rescan | E: | read and write ok |
| NT 3.51 | IDE-only (`uwnt4disk-msc-ide-only-nt351-r1`) | `Scsidisk load status c000010e`; alias key 00000000; `alias Scsidisk result 00000000` | D: | read and write ok |
| NT 3.50 | stick (`uwnt4disk-msc-stick-nt35-r1`) | `Scsidisk load status c000010e`; alias key 00000000; `alias Scsidisk result 00000000`, retained | D: | read and write ok |

The host log does not print the key's path. The path follows from the image,
whose descriptors the host suite checks. The IDE-only fixture covers NT 3.51
and NT 4.0 only. NT 3.50 is covered by the stick case, which also takes the
HARDWARE alias path. Not read: a restart after the alias (the NT 3.50 and
3.51 loader case of record 0098, section 1, unchanged for `Scsidisk`),
removal and replug after the alias load, and NT 3.1.

### A USB optical drive before the CD class late load

Emulator readings, single each, of task 5.11's reading before the change, on
QEMU's xHCI with QEMU's `usb-bot` and one `scsi-cd` holding an ISO 9660 image
(the class rig's `msc-cd` cases), attached at power-on, with rdc-winwdm's
`WDMHOST.SYS` (`e3e0b49a9b5369b1...`) started after log on and `rdcumsc.sys`
`185c9c77232da166...` (FD `0dc24ff1`, the code of `fe22b2bc`). Bases: NT 4.0
`433b8135de12e9e7...`, NT 3.51 `ece7cfbda07969ab...`.

| System | Case | Port, slot | Guest |
|---|---|---|---|
| NT 4.0 | ATAPI disk and ATAPI CD drive (`uwnt4disk-cdread-msc-cd-nt40-r2`) | ScsiPort2, slot 0 type 5 | `ST DRIVE none` |
| NT 4.0 | ATAPI disk, no CD drive (`uwnt4disk-cdread-msc-cd-nocd-nt40-r2`) | ScsiPort1, slot 0 type 5 | `ST DRIVE none` |
| NT 4.0 | Atdisk, no ATAPI port (`uwnt4disk-cdread-msc-cd-ide-only-nt40-r2`) | ScsiPort0, slot 0 type 5 | `ST DRIVE none` |
| NT 3.51 | ATAPI disk and ATAPI CD drive (`uwnt4disk-cdread-msc-cd-nt351-r2`) | ScsiPort1, slot 0 type 5 | `ST DRIVE none` |
| NT 3.51 | ATAPI disk, no CD drive (`uwnt4disk-cdread-msc-cd-nocd-nt351-r2`) | ScsiPort0, slot 0 type 5 | `ST DRIVE none` |
| NT 3.51 | Atdisk, no ATAPI port (`uwnt4disk-cdread-msc-cd-ide-only-nt351-r2`) | ScsiPort0, slot 0 type 5 | `ST DRIVE none` |

In every row the port and the optical slot were made and the guest found no
volume holding the medium's mark file in 18 tries, 10 s apart. The port's log
has no CD class lines: the side does not look for a CD class device, so these
readings do not show whether a `\Device\CdRomN` was made. A first attempt of
each (`-r1`) stopped in the rig, before the guest, on a floppy size check that
the readings lane's rig copy had already relaxed; the `-r2` runs use that copy
with the optical cases added. The NT 3.50 and NT 3.1 readings are recorded
below when read.

### The CD class late load on NT 4.0

Emulator readings, single each, on QEMU's xHCI with the drive, medium and
`WDMHOST.SYS` of the section before, on the same NT 4.0 base (FAT16), with
branch images of task 5.11. A has no copy of `Autorun` into the CD alias's key
(`rdcumsc.sys` `f4b75de363526611...`); B has it (`7ac75cc5c0bd64e2...`). Both
are from before the load of the CD file system (record 0029, section 11.3,
rule 10). The drive is target 4 in every row; targets 5 to 7 are covered by
the host suite only.

Where the path of a loaded alias points (record 0098, section 2): `cdrom.sys`
polls its drive when its registry path has `Autorun` 1. The rig sets the value
in the `Cdrom` key and counts the TEST UNIT READY commands of a wait typed as
40 s. In all three the class had an ATAPI drive at boot, so its load answered
C000010Eh, the alias loaded, `CdRom1` served the slot and got E:, the file on
the USB medium read and compared, and the ATAPI medium read by its own letter.

| Image | `Autorun` of `Cdrom` | In the alias's key | Commands in the wait |
|---|---|---|---|
| A (`fdcdrom3-path-nt40-r1`) | 1 | none | 0 |
| B (`fdcdrom3-ar0-nt40-r1`) | 0 | 0 | 0 |
| B (`fdcdrom3-ar1-nt40-r1`) | 1 | 1 | 9, and 9 after a restart |

A does not poll though the `Cdrom` key has 1, and B does: the class reads the
alias's key. The run of A fails its two `Autorun` checks by design. The run of
B with 1 failed the poll check of that time, which asked for 20; nine is what
a poll every fourth tick of a one-second timer gives, and the check now asks
for six. After the restart `Enum\Root` had the same number of keys as before
it, with one `LEGACY_RDCUSBCDCLASSALIAS`.

| Case, image B | Class | Guest |
|---|---|---|
| Stick (`fdcdrom3-stick-nt40-r1`) | the disk class's rescan; Harddisk1 is ScsiPort2 target 0 | E:, read and write ok |
| ATAPI disk, no CD drive (`fdcdrom3-nocd-nt40-r1`) | `Cdrom load status 00000000`; `CdRom0` on ScsiPort1 target 4; D: assigned | failed: `ST DRIVE none` |
| Atdisk, no ATAPI port (`fdcdrom3-ide-nt40-r1`) | `Cdrom load status 00000000`; `CdRom0` on ScsiPort0 target 4; D: assigned | failed: `ST DRIVE none` |

The two failures are the reason for rule 10: with no CD drive at boot nothing
had loaded the CD file system, so the letter led to no volume.

### The CD file system loaded with the class, NT 4.0, 3.51 and 3.1

Emulator readings, single each, with the image that loads `Cdfs`
(`rdcumsc.sys` `c443d775b4ec0e07...`, x86, 72 imports, the same names as image
B above). `WDMHOST.SYS`, drive and medium are those of the two sections before.
Bases: NT 4.0 `433b8135de12e9e7...` (FAT16), NT 3.51 `ece7cfbda07969ab...`
(FAT16), NT 3.1 `9e6ae4c18489eeed...` (NTFS). The drive is target 4 in every
row.

| System | Case | Class and file system | Guest |
|---|---|---|---|
| NT 4.0 | ATAPI disk, no CD drive (`fdcdrom3-nocd-nt40-r4`) | `Cdrom` 00000000, `Cdfs` 00000000; `CdRom0` on ScsiPort1 | D:, file reads |
| NT 4.0 | Atdisk, no ATAPI port (`fdcdrom3-ide-nt40-r3`) | `Cdrom` 00000000, `Cdfs` 00000000; `CdRom0` on ScsiPort0 | D:, file reads |
| NT 4.0 | ATAPI disk and CD drive, `Autorun` 0 (`fdcdrom3-ar0-nt40-r3`) | `Cdrom` C000010Eh, its alias 00000000, `Cdfs` not asked for; `CdRom1` on ScsiPort2 | E:, file reads; ATAPI medium reads by D:; 0 polls |
| NT 4.0 | the same, `Autorun` 1, and a restart (`fdcdrom3-ar1-nt40-r3`) | the same on both starts | the same; 10 polls, 11 after the restart |
| NT 4.0 | stick (`fdcdrom3-stick-nt40-r3`) | the disk class's rescan; Harddisk1 is ScsiPort2 target 0 | E:, read and write ok |
| NT 3.51 | ATAPI disk, no CD drive (`fdcdrom3-nocd-nt351-r1`) | `Scsicdrm` 00000000, `Cdfs` 00000000; `CdRom0` on ScsiPort0 | D:, file reads |
| NT 3.1 | no CD drive (`fdcdrom3-nocd-nt31-r2`) | `Scsicdrm` 00000000, `Cdfs` 00000000; `CdRom0` on ScsiPort0 | D:, file reads |

The two NT 4.0 cases without a CD drive are those that failed with image B.
Three runs stopped in the rig before the driver was loaded and read nothing:
`fdcdrom3-nocd-nt40-r2` and `-r3` (a header the rig reads was missing from the
staged copy) and `fdcdrom3-nocd-nt31-r1` (NT 3.1 did not find the files of the
rig copy's 2.88 MB floppy; `-r2` has the controller's driver on a second
1.44 MB floppy, B:).

Not read with this image: NT 3.50; NT 3.51 with an ATAPI CD drive and on
Atdisk; the stick on NT 3.1 to 3.51; NT 4.0 and 3.51 on NTFS; targets 5 to 7
(host suite only); a second CD drive; and a real drive.

### The release 0.2.1.0 image on Windows NT 4.0

Emulator readings, one run each, with `releases/storage/98-me/rdcumsc.sys`
(SHA-256
`19e0a3d629fb1a96ca6af310b6bbf737352cccb82923d037a513e3aed293fdf3`) on QEMU
xHCI. A USB stick (case `msc-stick`): the drive letter, a known file read and
a file written and read back, every check passed. A USB CD drive with no other
CD drive in the computer (case `msc-cd-nocd`): the CD class and `Cdfs`
loaded, the drive got its letter and a known file was read; every check
passed, and writing was not read (the medium is read-only).
