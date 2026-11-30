# 0071. Force Bulk-Only for the real StoreJet xHCI reading

Status: proposed. Host self-tests passed. The single forced
[Bulk-Only emulator readings](../testing/storejet-release-1.md#forced-bulk-only-over-rdc-xhci)
passed on Windows XP SP3, Windows 2000 SP4 and Windows 7 x86 over RDC xHCI.
The [maintainers' StoreJet decision](../roadmap.md#storejet-release-1-acceptance)
accepted the result for release 1.

The rig reads the physical dual-alternate StoreJet in Bulk-Only mode
over QEMU xHCI.
The reading builds on [record 0052](0052-uas-inf-binding-and-high-speed-bulk.md)'s
transport and inbox binding, and on rdc-usb-windows
(commit b932a756a953b9a623bff04e7f3bc75a5583112d)
`src/wdm/rdcu_hcd_ctl.c` (HCD_MACHINE_KEY, HCD_VALUE_FORCE_BOT,
HCD_VALUE_BOT_OWN_ID, hcdReadDwordFrom) and `docs/using/settings.md`
("Where the values are" and the two settings' rows). The machine-wide
values in Services\RdcUsb take precedence over the per-controller
values. At SuperSpeed the UAS engine requires streams. QEMU's Windows
usb-host backend can refuse their allocation.

With case uas, device storejet and policy force, set RdcUsbForceBulkOnly
to 1 and RdcUsbBulkOnlyOwnId to 0 before the device is attached. Leave
stream settings and USBSTOR in place. Attach once on the root port
after restart and readback of the settings and the running rdcuxhci
service. Require one standard StoreJet instance bound to USBSTOR and
a started E0CM tree path through the RDC xHCI root hub to the QEMU
controller.

Before writing RDCUSJ.BIN on the designated scratch drive, the guest
maps the drive letter through WMI to its USBSTOR disk and checks that
disk's instance ID against the StoreJet's E0CM subtree. The unbuffered
file probe writes and reads back the test file and compares its bytes.
Record transport bot. Require SuperSpeed and capture evidence of
WRITE(10) and READ(10) carrying the test payload, each with its own
matching successful, zero-residue BOT status. Mark the corresponding
UAS checks not_read. Release 2 task 4.8 tracks the physical SuperSpeed
UAS reading. The other StoreJet modes and the libusb stop rule retain
their existing behavior.

Host self-tests cover the accepted and rejected options, the staged
registry file, the generated guest batch file and BOT verdicts over
synthetic captures. The [StoreJet test record](../testing/storejet-release-1.md#forced-bulk-only-over-rdc-xhci)
has the three passthrough results.
