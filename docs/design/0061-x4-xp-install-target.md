# 0061 - The Sound Blaster X4 install target on XP

Status: proposed; finding F4, roadmap task 7.10. A repeat with the revised
rig is owed.

Both `final.realdev.wxp-x4-ehci-rec-r2` and `-r3` passed the real 041E:3278
through QEMU `usb-host` to XP SP3 on EHCI at 480 Mb/s. Their USB captures
carry the same 1,143-byte configuration as the host read. The IAD for
interfaces 3 through 6 is 01/00/20. Interface 3 is AudioControl 01/01/20,
its class header says 2.00, and interfaces 4 through 6 are AudioStreaming.
The IAD at interface 1 spans CDC control and data; interface 0 is HID.

Both guest trees show `usbccgp` started on the parent, `HidUsb` started on
MI_00, MI_01 unbound at problem 28, and `usbaudio` with `sbemul` on MI_03
at problem 10. The wizard ran an automatic search and ended without
finding software for the node it displayed. The serial log has no
`rdcuaud` devnode and reports zero wave devices. The staged INF's XP
section has both protocol-20 class IDs, `USB\Class_01&SubClass_00&Prot_20`
for the IAD and `USB\Class_01&SubClass_01&Prot_20` for AudioControl.
The earlier usb-wdm-free real X4 reading on XP SP3/EHCI ("X4 UAC2 M0 and
CDC on XP", the source of the `sbx4-xpconf` fixture) confirms MI_03 and
the exact 01/00/20 compatible ID. In a separate XP SP3 test with an
emulated UAC2 function, its co-installer probe observed XP select signed
`wdma_usb.inf` at rank 0x2002 over the unsigned UAC2 INF at 0xA000.
The F4 records omit the ranks and the manual install's target and timing
relative to PnP. The class-installer returned success but no final
devnode carried `rdcuaud`. The earlier readings make inbox ranking and
install ordering the leading explanations for F4.

The XP rig targets the observed MI_03 instance prefix directly. Its former
first attempt depended on the IAD-compatible ID and its fallback targeted
HID. Neither F4 log shows a failed first attempt followed by a retry.
Keep the product INF policy while the result is open. Use the same
SetupAPI installer and collect the PnP IDs, bound INF, match, service, and
problem before install, immediately after, and after the start wait. Turn
on timestamped verbose XP SetupAPI logging before staging and extract the
fresh log through the E0 serial log markers. The older package lacked the current
installer's pending-install wait report, so rebuild both guest programs.

The host checks pin MI_03 as the sole manual target and check the order of
the snapshots. The guest rerun must show which candidate XP selected and
why, whether the manual install stayed on MI_03, and what problem and wave
devices it left. If the guest confirms a missing class match, the next
candidate product change is a manufacturer INF entry for the MI_03 child.
If `rdcuaud` binds there but reports problem 10, the next evidence needed
is its start NTSTATUS and the configuration and interface-selection
responses from that PDO.

Host verification passed: the audio rig self-test, MSVC 6 builds of
`audgd.exe` and `midiinst.exe`, `test-aufe.ps1` (138 checks and 29 altered
copies caught per compiler), and the `test-audio.ps1` plan part (26,351
checks each on MSVC 6 /Od, MSVC 6 /O2, and Open Watcom). The rig change
has yet to be read in an XP guest.

Windows 98 SE reading with the real X4, read twice: the rig's `usb-ehci` is
QEMU's ICH4 EHCI, 8086:24CD, on a base that holds NUSB 3.3e, whose `USB2.INF`
names that id and carries `PCI\CC_0C0320`, `rdcuehci.inf`'s only id, at the
same rank. The wizard installed `usbehci` and `rdcuehci` never started. The
rig now takes the controller per system, 98 SE `ich9-usb-ehci1,id=xh` (8086:293A;
NUSB 3.3e's INF has no line for it, but its generic entry matches at the same
rank and later NUSB names it outright, so the 98 SE base must not hold NUSB:
`w98se-nonusb.qcow2`), XP `usb-ehci,id=xh`, each a lone EHCI with no companions
(the X4 is high speed); `result.json` records the one used. The reading is in
`docs/testing/x4-passthrough.md`.
