# 0056: NT boot storage case controllers

The maintainers request the boot storage case on NT 3.1, 3.5, 3.51 and
4.0 with xHCI, EHCI, UHCI and OHCI. The default remains xHCI at PCI slot
5. Other cases retain their machines and installation steps.

EHCI uses ich9-usb-ehci1 with three ich9-usb-uhci companions sharing its bus,
with firstport 0, 2 and 4. The storage device is on EHCI port 1 at high
speed. Plain UHCI uses piix3-usb-uhci; OHCI uses pci-ohci. The boot
provider check expects rdcuehci.sys for these three controllers and
rdcuxhci.sys for xHCI. Results and the host log record the choice.

Hosted boot readings on NT 3.1, 3.5, 3.51 and 4.0 require the host build that
finds the kernel and HAL before the loader supplies its driver record
(rdc-winwdm record 0035, section 5). The package check uses the same
fallback log string as the NT UAS boot check. Host fixtures cover a
host with the provider name alone and one with both strings.

NT 3.1 keeps its system disk on IDE. Its raw NTFS copy is installed in a
first guest start with a host-made 40 MB FAT16 disk at IDE index 1 (D:),
containing BOOTINST.EXE, SCSIDISK.SYS, WDMHOST.SYS and RDCUBOOT.SYS from
the package, all with 8.3 names. The system remains C: at IDE index 0.
The floppy starts empty and receives A:\BOOTINST.TXT. The installer takes
its source folder as its first argument, defaulting to A:\ for older use;
Program Manager runs "d:\bootinst d:\". This avoids the 1.44 MB limit now
exceeded by the boot provider and the other files together. The installer
writes the boot services and storage binding, enables Scsidisk in SCSI
Class, and sets ErrorMode to 2. It leaves Atdisk alone. Program Manager
runs the installer; only a final BOOTINST OK permits shutdown and the
case's subsequent start. Missing, failed or incomplete output prevents
that start. The second start uses the normal case floppy. All evidence
comes from floppies, COM1 and the debug console; NTFS is never edited.

Host checks cover all sixteen machine argument combinations, installation
disk contents with combined install files exceeding floppy capacity, the
empty log floppy, success and failure output, and installation before the
case start. Altered copies hold the controller selection and installation
gate to these checks. No guest reading is part of this implementation.

NT 3.1 ignores the registry ErrorMode value for the command prompt's
empty-drive probes. For msc-boot on that system alone the package must
also hold ERRMODE.EXE, whose hash is recorded and which travels on the
case floppy beside HOSTCTL.EXE. The rig types "a:\errmode a:\run.cmd".
The launcher sets SEM_FAILCRITICALERRORS and runs the remaining command
line through cmd.exe /c, with inherited handles and error mode in the
same console. It waits and returns the child's exit code, or 1 if the
child cannot start. RUN.CMD and every other system's floppy and typed
command remain unchanged. Host checks cover the package refusal and
hash, the case floppy and typed command for each system; an altered
copy reverting the NT 3.1 command must fail those checks. The launcher
uses only the NT 3.1 Win32 interface and no C run time, with console
subsystem version 3.10.

## System disk and Setup readings

The rig adds two readings for NT 3.1, 3.5, 3.51 and 4.0 on the same four
controllers. ntsysusb.py copies an installed disk and starts the copy twice
as usb-storage on port 1, with bootindex 0 and no IDE system disk. The first
start writes C:\USBW.TXT; the second copies it, and the host reads back the
bytes to check the write across the restart. NT 3.5 and 3.51 have Atdisk
set to Start 4 in the copy, since there is no IDE disk. Their FAT16 copies
are prepared and read offline through ntboot.py.

NT 3.1 keeps its NTFS copy untouched offline. Its installation start uses
the 40 MB FAT16 source disk at D: and the empty log floppy described above,
then runs "d:\bootinst d:\ /usbsys". BOOTINST OK gates the USB starts.
The /usbsys option sets Services\Atdisk Start to 4 and writes the OHCI test
setting below. Without that option the msc-boot installation still leaves
Atdisk alone. The first USB start writes C:\USBW.TXT; the second copies it
to A:\USBW2.TXT for the host to read. The source disk is used only during
installation, not during either USB start.

For the OHCI system-disk reading, ntsysusb.py writes the DWORD
RdcUsbOhciOutPackets with value 32 under the current control set's
Services\WDMHOST\Drivers\rdcuehci\AddReg\PCI#CC_0C0310\Driver key.
The NT 3.1 /usbsys installation writes this key for every controller choice;
the offline preparation on the other systems writes it only for OHCI.
QEMU 11.1's OHCI emulation stops a controller when one bulk OUT TD takes
more than 33 packets in one frame, reporting
"ohci: Too many endpoint descriptors in loop". This is rdc-usb-core record
0009's test setting, used for this emulator reading.

The host's BootQuietMs is 4000 ms, following rdc-usb-windows question 1930;
BootWaitMs remains 10000 ms. Both come from the driver disk's
[Config.wdmhost]. ntboot.py's WAITS also includes BootDiskWaitMs 25000
from the hosted USB boot conversion preset in rdc-usb-windows
(`src/bootconv/rdcubcp.c`). The rigs write the wait values they use
under Services\WDMHOST.

ntsetusb.py reads text-mode Setup onto an empty USB disk using the NT
driver disk from rdc-usb-windows. It supplies txtsetup.oem, rdcuboot.tag,
rdcuboot.sys and WDMHOST.SYS on a 2.88 MB FAT12 floppy. NT 3.x starts from
its Setup floppies and NT 4.0 from its CD. The answers select the driver
disk's entry, a whole-disk FAT partition and \WINNT, then the restart.
NT 3.5 uses its CD on an NCR 53C810; the skip-detect option selects the
named CD adapter before the driver disk's entry.

At phase 1's end, after ENTER at ENTER=Restart Computer, an unchanged
Restarting computer screen for 90 seconds (180 on NT 3.51, matching the
other system-scaled wait) completes the text-mode part only. The script
records that the restart did not happen by itself within that time in
the log and result.json, quits QEMU, reads the disk offline and proceeds
to phase 2. The restart check remains not-read, not passed. A QEMU
shutdown after ENTER keeps the ordinary restart path. Any screen change
starts the unchanged-screen wait again; no ENTER means no fallback.
The partition disk detector accepts both the older numbered disk text
and the observed 500 MB Disk on Unknown Adapter form. Host selftests
exercise these forms, the scaled boundary, changed screens, the ENTER
gate, QEMU shutdown, and continuation through offline reading and phase 2.

The Setup list walk identifies the bar by the minority attribute among
nonblank list rows between the instructions and ENTER=Select, without
assuming a colour. Each Down reads attributes before and after and checks
that the bar is on a changed row. A repeated highlighted text ends an
unsuccessful walk and the log records the rows seen. Made-up VGA buffers
cover reverse video, a light foreground, scrolling and an absent target.
With skip-detect, the recognized-devices screen may arrive without the
skip prompt: an existing CD adapter avoids adding it again; a list showing
none still requires the named CD adapter before the driver disk's entry.


After text-mode Setup, the script reads the FAT16 disk offline: BOOT.INI,
NTBOOTDD.SYS, NTLDR, NTDETECT.COM and the SYSTEM hive's boot services and
hosted-driver keys. These are observations. It then starts the installed
disk from USB and checks that the graphic screen holds for 120 seconds
as the first GUI-mode Setup start. It does not complete GUI-mode Setup.

ntusbrig.py supplies the shared helper lookup, checks, observations and
result.json verdicts. Both readings retain logs and screens, refuse a
nonempty run folder and distinguish a failed check, an unfinished reading,
a STOP and refused input. Host selftests cover the system and controller
arguments, the install source and gate, boot keys and waits, disk and
floppy read-back, Setup answers and highlighted rows, offline observations
and verdicts over made-up logs. The counts are recorded in
../testing/nt-boot-controller-rig.md.

The guest readings from which these scripts were ported belong to
rdc-usb-windows: docs/testing/nt-system-on-usb.md and
docs/testing/nt-bootroute.md there. Readings of the scripts here are
recorded in ../testing/nt-boot-controller-rig.md.

### Loader errors during a system disk reading

During the boot watch, read the loader's VGA text alongside the STOP
check. A missing-or-corrupt file message with its path under the OS
Loader heading ends that start, even if the emulator is still running.
Keep the text and the screen from that poll. A loader menu continues
through the existing watch. The host selftest supplies both screens as
text and checks that the error ends the watch before any logon keys.

## Prepared FAT16 partition for text-mode Setup

The optional --prepartition run starts with one active primary FAT16
partition (type 06), from LBA 63 through the last whole cylinder of the
image at the measured SeaBIOS translation of 16 heads and 63 sectors per
track. The MBR carries a fixed disk signature and the rig's boot code. The FAT16
BPB uses the same geometry and partition offset. Setup selects the existing
C: FAT partition and keeps its file system when offered, or formats it as
FAT. The ordinary blank-disk run retains its existing answers.

NT 4.0 Setup can keep the prepared partition and leave the MBR code
area as it found it. The BIOS loads the MBR at 0000:7C00. The rig's own
16-bit assembly routine copies all 512 bytes to 0000:0600 so the
partition table stays available when the boot sector takes over at
0000:7C00. It looks for the active flag in the four entries and uses the
BIOS boot drive. It checks INT 13h extensions with AH=41h and tries
AH=42h with the entry's start LBA. If the extensions are unavailable
or the read fails, it uses AH=02h with the entry's starting CHS. It checks the
partition boot sector's 55AA signature and jumps to it with DL set to
the boot drive and DS:SI pointing to the relocated entry. A missing
active entry, failed read or bad signature prints a message and halts.

The rig embeds the assembled bytes in Python and writes them within
offsets 0-439. The disk signature, partition entries and 55AA keep their
offsets and values. Assembly is needed only to regenerate or check the
bytes. The offline reading compares the entire code area with the
prepared bytes and records the partition and BPB as before. Host
selftests check the code size and assembly, the prepared MBR and FAT16
layout, unchanged and changed code areas, and the Setup answers.
