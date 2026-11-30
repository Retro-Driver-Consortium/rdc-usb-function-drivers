# 0068. Read-only real storage probe

Status: proposed.

The Windows storage rig can give its NT 5 guest one physical Bulk-Only
device after the controller and an exact hardware-id test binding have
been installed on the overlay. The released storage image and its
installation file keep their existing behavior.

Build a separate x86 reading image with `-ReadOnlyProbe -LogE9` and an
explicit build output directory. Windows itself may write to a mounted
FAT volume, so all legs use this image. At the common storage command
boundary, send only the CDBs needed for discovery and reads. Allow
TEST UNIT READY without data and a short list of data-in commands, with
READ CAPACITY(16) restricted to its service action. Complete ordinary
START STOP UNIT locally when it asks for neither load nor eject and no
power condition change beyond start or stop. A stop sent to the device
could flush its cache (SBC-3, START STOP UNIT). Refuse other commands
with CHECK CONDITION and ILLEGAL REQUEST / INVALID COMMAND OPERATION
CODE (05h/20h/00h), before command emulation or transport dispatch. The
transport boundary also guards commands generated inside the core. The
reading image does not enter
the WDM UAS path. Attach through the guest request after boot, so that
firmware does not see the real device. Treat a missing guard, a failed
controller install or a failed storage stage as a refusal to attach.
On the overlay, set the USBSTOR INF aside and disable the USBSTOR
service before staging. After reboot, verify the selected controller
service is running and the USBSTOR exclusion still holds.

Cover 18 combinations of Windows XP or 2000, SanDisk U3 Titanium
(0781:5408), SanDisk 3.2Gen1 (0781:55AB) or Verbatim BD drive
(18A5:0428), and EHCI, UHCI or OHCI. On both systems EHCI uses
`rdcuehci` from the rdc-usb-windows package. UHCI and OHCI use the inbox
HCD. Start with the three XP EHCI legs.

Read INQUIRY, capacity and two blocks using the storage
driver's virtual SCSI port. The probe build gives the port a private
link so the probe cannot open an unrelated port. Probe target IDs on
path 0, LUN 0. Ignore the virtual port's synthetic empty-slot INQUIRY
identity when counting physical USB units. For a CD unit, also
read the TOC or record NOT READY / MEDIUM NOT PRESENT. Match the
Bulk-Only start to the attached hardware ID. The NT 5
side does not provide Plug and Play disk or CD children, so mounted
letters, directories and file reads are outside this reading. Windows
98 SE storage is outside this round.

On Windows 2000, keep EHCI out of setup and require the USBD repair
check from record 0067 before the first boot with EHCI. E0 handles the
initial wait for desktop or boot output. Once COM1 lines begin, end a
physical storage boot after 300 seconds without a new line. Keep a
screen of the stopped boot and refuse a further start. Host tests
check both sides of the Windows 2000 EHCI gate, the watchdog limit
selected for each device type, and the watchdog on a slow boot.

Record an explicit speed refusal separately from an absent device or
other attach failure. Keep the same libusb stop rule as the StoreJet
reading. The SD32 reading reports whether the device configuration
read at the guest's link speed contains a UAS alternate. Exercise the
verdicts and generated guest command on the host before a guest run.

The U3 Titanium unit used here returned 00h to GET_MAX_LUN in the XP
EHCI capture (frames 49-50) and in the DOS harness. Expect its single
disk LUN. This unit has no U3 CD LUN. These physical devices leave
multiple LUNs and the U3 CD LUN untested. The U3 unit also returned
one byte to device GET_STATUS, whose response is two bytes (USB 2.0,
section 9.4.5). The Verbatim unit remains the optical reading.

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
