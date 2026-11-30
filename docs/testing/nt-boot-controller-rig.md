# NT boot storage rig host checks

Record 0056 extends msc-boot to the four controllers (xHCI, EHCI with its three UHCI companions, UHCI,
OHCI) and to NT 3.1, 3.5, 3.51 and 4.0 (NT 3.1 installed inside the guest). Host checks, no guest:

- run_clswdm.py selftest: 4401 checks passed, none failed. They include, for each system and each
  controller, the QEMU devices of msc-boot, the EHCI companions and the stick on port 1, the NT 3.1
  FAT16 source disk on IDE index 1 with its four 8.3 files, the empty log floppy, the raw copy with no
  offline editor, the Run line that starts the installer from D:, the order of the install phase and its refusal on
  failed or incomplete output, and, for NT 3.1 alone, ERRMODE.EXE in the package, its hash, the case
  floppy and the typed line a:\errmode a:\run.cmd.
- test_stochecks.py: 1410 assertions passed, none failed; all 56 altered copies caught (the
  controller's own hosted image is asked for from the boot provider).
- rig_alter.py: the unaltered copy passed and all 34 altered copies failed their selftest (35 variants,
  none unexpected).
- build-rdcubtin.cmd: MSVC 6 built BOOTINST.EXE (5120 bytes, warnings as errors), console subsystem 3.10,
  imports KERNEL32, ADVAPI32 and USER32 only, no C run time library. build-rdcuerrm.cmd built ERRMODE.EXE
  (2560 bytes) the same way, console 3.10, KERNEL32 only; four manual host runs of it (single readings,
  not a committed test) covered exit-code forwarding, quoted and unquoted program paths, missing
  arguments and inherited output.

Guest readings (emulator, single each): msc-boot on NT 3.1 passed all 13 checks on xHCI, EHCI with its
three UHCI companions, UHCI and OHCI (the installer ran in a first start from the FAT16 disk on IDE
index 1, BOOTINST OK, and the case start ran through ERRMODE.EXE; before the launcher the four cells
stopped at a No Disk box on an empty slot's letter). msc-boot on NT 3.5, 3.51 and 4.0 passed 12 of 12
on the same four controllers (the NT 3.5 base with its failing ncrc810 service disabled in the boot
copy).

## System disk and Setup script host checks

The two added readings of record 0056 have host checks only. ntsysusb.py
starts a copied installed system twice from USB without an IDE system
disk and checks a write across the restart. NT 3.1 installs first from the
FAT16 source disk at D:, running "d:\bootinst d:\ /usbsys" and requiring
BOOTINST OK on the empty log floppy. Its NTFS copy is never read or edited
offline; the second USB start copies the first start's file to the floppy
for the host. The other systems use offline FAT16 preparation and read-back;
NT 3.5 and 3.51 also set Atdisk Start to 4 in the copied system.

The NT 3.1 /usbsys option sets Atdisk Start to 4 and writes the DWORD
RdcUsbOhciOutPackets 32 under the current control set's
Services\WDMHOST\Drivers\rdcuehci\AddReg\PCI#CC_0C0310\Driver key.
That installer writes the setting for every controller choice; the other
systems' offline keys add it only for OHCI. QEMU 11.1's OHCI emulation
stops a controller when one bulk OUT TD takes more than 33 packets in one
frame ("ohci: Too many endpoint descriptors in loop"). This uses
rdc-usb-core record 0009's test setting. The host's BootQuietMs is 4000 ms
following rdc-usb-windows question 1930, with BootWaitMs still 10000 ms,
in both ntboot.py's WAITS and the NT 3.1 installer.

ntsetusb.py runs text-mode Setup onto an empty USB disk from the NT driver
disk, reads BOOT.INI, the loader files including NTBOOTDD.SYS and the
SYSTEM hive's boot services and hosted-driver keys offline, then starts
from USB until the graphic screen holds for 120 seconds as GUI-mode Setup.
The offline values are observations; completion of GUI-mode Setup is not
read. NT 3.5 uses its CD on an NCR 53C810. ntusbrig.py supplies the common
helpers, checks, observations and result.json verdicts.

Host runs on this branch:

- ntsysusb.py selftest: 199 checks, 0 failed. System and controller
  arguments, NT 3.1 installation source and command, empty log floppy,
  boot services, waits, OHCI keys and hive write-back, and verdicts over
  made-up logs.
- ntsetusb.py selftest: 189 checks, 0 failed. System and controller
  arguments, the 2.88 MB FAT12 floppy through a separate reader, Setup
  answers and highlighted rows, offline FAT16 and SYSTEM hive observations,
  missing loader and bad hive cases, and verdicts over made-up logs.
- run_clswdm.py selftest: 4467 checks, 0 failed.
- test_stochecks.py: 1410 assertions, 0 failed; 56 of 56 altered copies caught.
- Text check: 1146 files, all ASCII with CRLF.

After the NT 4.0 list-walk and detection-screen fixes, ntsetusb.py selftest
passes 206 checks with 0 failed. Made-up VGA buffers cover reverse video,
a light foreground, the first cell outside the bar, a scrolled target,
an absent target stopping on wrap, and rejection of an unrelated changed
row. Prompt fixtures cover a detected CD adapter, an explicit empty list,
and entry directly at the adapter list without the detection prompt.
The text check passes on 1146 files, all ASCII with CRLF. No guest was
run for these fixes.

After the phase 1 restart fallback and disk-list detection fixes,
ntsetusb.py selftest passes 268 checks with 0 failed. A fake clock and
QEMU exercise an unchanged restart screen for 90 seconds, NT 3.51's
180-second wait, a changed screen restarting that wait, the ENTER gate,
a QEMU shutdown and a STOP screen. They check that QEMU quits before
offline reading and phase 2, that text-mode completion passes separately,
and that a stalled restart is logged and observed in result.json with
the restart check not-read and the overall verdict NOT FINISHED. Disk
fixtures cover Unknown Adapter and both older listing forms. These are
host fixtures; no guest was run for this fix. The text check passes on
1181 files, all ASCII with CRLF.

With --prepartition, ntsetusb.py passes 280 host checks with 0 failed.
The new fixtures read the MBR, FAT16 BPB and both FATs, exercise the
existing-partition and format answers, and verify that the offline
reading detects a change to the zero-filled MBR code area. The ntboot.py
helper passes 15 host checks with 0 failed. The text check passes on
1183 files, all ASCII with CRLF.

The guest readings of the scripts from which these were ported are
rdc-usb-windows's, recorded in its docs/testing/nt-system-on-usb.md and
docs/testing/nt-bootroute.md.

## Prepared MBR on NT 4.0

In a single QEMU xHCI reading with the original zero-filled MBR code
area, NT 4.0 Setup kept the prepared active type 06 partition at LBA
63, starting at CHS 0/1/1 and ending at 1014/15/63. The partition boot
sector's BPB still had 63 hidden sectors, 16 heads and 63 sectors per
track. Text-mode Setup restarted by itself and left the MBR code area
zero. The first start from the USB disk timed out before GUI-mode Setup.

With the rig's boot code, ntsetusb.py selftest passes 284 host checks
with 0 failed. The 232 assembled bytes match the Python literal and fit
before the disk signature. The fixture checks the disk signature, all
four partition entries and 55AA, and changes a padding byte to check
that the offline comparison covers all 440 bytes of the code area.
The text check passes on 1184 files, all ASCII with CRLF.

A QEMU BIOS fixture put the active entry in slot four and used
different destination sectors for its LBA and CHS addresses. The VBR
reached through AH=42h saw DL=80h and DS:SI=0000:07EE. The VBR reached
through AH=02h saw the same registers both when the fixture rejected
AH=41h and when it rejected AH=42h. Separate fixture disks with no
active entry, unreadable sector addresses or a missing VBR signature
each displayed "MBR boot error" and halted the CPU.

In a single QEMU xHCI run with the new MBR, NT 4.0 Setup selected the
prepared FAT16 partition and kept its file system. Text mode completed.
The rig quit QEMU after the restart screen stayed unchanged for 90
seconds. The offline comparison found all 440 code bytes as written,
with the same disk signature, partition entry and BPB geometry. The
first USB start reached the NT 4.0 SP1 kernel banner and the GUI-mode
Setup wizard, which stayed on screen for 120 seconds. The GUI-mode
screen check passed. The rig reported NOT FINISHED because the
automatic restart check was not-read.

## NT 3.51 Run dialog host checks

Record 0070 adds up to three attempts at each start. The rig waits for
a stable active Program Manager screen, requests File Run, and types
only after it sees the Run caption and command edit field. The first
desktop wait allows 180 seconds, later attempts allow 60 seconds, and
each dialog wait allows 30 seconds, including the NT 3.51 scale. The
desktop must hold for 16 seconds. Each attempt logs its outcome and
saves a PNG, with the last sampled desktop and dialog frames kept as
PPM files when reached. Escape follows an unsuccessful attempt while
the guest is running. If the guest stops or all attempts fail, the
command is left unread.

Host runs: ntsysusb.py passed 216 checks, ntsetusb.py passed 284
(including the assembled MBR comparison), and run_clswdm.py passed
6262, each with 0 failed. The screen fixtures cover the caption in
row 0, a plain blue screen, shifted and resized edit fields, and
rejection of a line without an edit interior. A fake clock and guest
cover the stability wait, scaled retry waits, capture requests,
successful retry, shutdown and exhaustion. The text check passed on
1196 files, all ASCII with CRLF.

The positive Run-dialog fixtures are made up. Task 5.8-R owes actual
NT 3.51 Run-dialog captures and the write across restart on QEMU OHCI
and UHCI.

## NT loader failure during the boot watch

In one QEMU NT 3.51 OHCI run, the first start wrote the first marker.
At shutdown the host powered down the storage stack, after which
fourteen WRITE(10) requests failed. The second start's OS Loader
screen reported that the SYSTEM hive was missing or corrupt. The
blinking cursor kept the full-image settle comparison changing, and
the rig proceeded to its logon sequence even though the loader had
already failed. The second start produced no driver trace.

The system disk selftest passed 219 checks, including a loader menu
followed by the missing-hive message. The test checks that the boot
watch ends during that poll, saves the VGA text and requests an error
screenshot before any logon keys. Two-start OHCI and UHCI readings
with the corrected host are owed.
