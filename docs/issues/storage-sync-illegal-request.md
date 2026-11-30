# A failed SYNCHRONIZE CACHE with ILLEGAL REQUEST taken as flushed

**State:** changed in the storage core (record 0004, section 13), host tests only; open until rdc-usb-dos has read it again at a pin that holds the change. The report is rdc-usb-dos's issue 0011 (`docs/issues/` there), which has the observation in full.

**What was observed** (there): QEMU 11.1.0, `usb-bot` with two `scsi-hd`, MS-DOS 6.22 and FreeDOS 1.4 on UHCI. The second unit's SYNCHRONIZE CACHE ended with CHECK CONDITION, and REQUEST SENSE to that unit answered ILLEGAL REQUEST, 25h (LOGICAL UNIT NOT SUPPORTED), where QEMU had built ABORTED COMMAND 00h/06h. The driver logged "removed safely". Unit 0 of the same device, and a `usb-storage` stick, gave the sense data and were refused. No machine was read.

**The cause here:** `UsbScsiSync` (`src/basic/storage/rdcumsco.c`), any ILLEGAL REQUEST taken as a device that does not know the command; from WINUSB 1.2's `msc_flush`, by record 0004, section 9. That QEMU answers REQUEST SENSE on any unit but 0 in its own way is QEMU's. WINUSB 1.4-pre does not solve it (record 0004, section 13).

**The change:** 20h/00h and 24h/00h alone (and NOT READY 3Ah, and NO SENSE, as before); the same for a SYNCHRONIZE CACHE a host sends; the sense data read in both formats, a deferred error a failure. Found beside it: over UAS, a descriptor-format ABORTED COMMAND or MEDIUM ERROR could read as NO SENSE, flushed.

**What would close it:** rdc-usb-dos's reading 3 (its record 0012, section 11) on unit 1 again, the removal refused; and a reading of a real device that does not know the command, its removal made.
