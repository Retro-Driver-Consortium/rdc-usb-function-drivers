# 0069 - Windows XP RNDIS start on the emulator

Answered by the maintainers (maintainers: "Fix these confirmed faults";
roadmap question 1332, task 11.2-R).

## 1. Where the start stopped

XP selected Rndis5 by class id and installed its usb_rndisx service.
The start still stopped at code 10. The USB trace on the same device kind
shows a successful RNDIS initialize, followed by a QUERY for
OID_GEN_SUPPORTED_LIST with message length 28, information offset 20 and
information length zero. The offset is relative to byte 8, so this empty
buffer starts at the end of the message.

The model's rndis_query_response rejects that offset in
hw/usb/dev-network.c, lines 919 to 923, in the RDC models tree for
QEMU 11.1.2 at commit 4cb3586. That change already accepts endpoint halt
clears, which also stalled before 4cb3586. The same QEMU 11.1.2 model
file at commit 03e7fe3 accepts the empty buffer at the end and guards
a short packet-filter SET before reading its four bytes. The emulator
fix belongs to that model. The INF still binds the same class ids to
Windows' own install sections.

## 2. How to read it again

Use XP SP3 on PIIX3 UHCI with the corrected usb-net model and the current
packaged INF over a fresh overlay. Require the RDC device name, its
matching WMI driver record, problem code zero, a connected adapter,
an address by DHCP and a reply from the gateway. The binding check
accepts the INF's own filename or Windows' published OEM filename,
with the RDC provider and the selected device's name. Treat an absent
driver record as unread. Exercise both names, a missing record and
contrary records in the host self-test.

## 3. Guest reading

The single emulator repeat for task 11.2-R passed all eight checks on
Windows XP SP3 over PIIX3 UHCI with the corrected model. WMI identified
rdcurnds.inf for the selected device, which started with problem code
zero. The adapter connected, got 10.0.2.15 by DHCP and reached the
gateway at 10.0.2.2. See [the readings](../testing/inf-packages.md).
