# 0100 - RNDIS and CDC devices bound by the selected interface, never by a device id

Status: proposed, a draft for the maintainers' agreement (`AGENTS.md`, "How work is done"; [README](README.md), "What a record contains"). Roadmap task 11.2 (the INF-only packages, `rdcurnds.inf` among them); its choice is roadmap question 1441. It changes no driver and no INF: it states the binding rule `src/class/inf/rdcurnds.inf` already follows, the rule `scripts/check-rndisinf.py` holds it to, and what rdc-usb-windows's bus ids must give for the rule to bind a class-02 RNDIS device behind RDC's own controllers.

## 1. What it answers

`rdcurnds.inf` binds Windows' own RNDIS driver (`netrndis.inf`'s `usb_rndis.ndi` on XP and Vista, `usbrndis6.ndi` on 7) by four class ids: 02/02/FF, E0/01/03, EF/01/01 and EF/04/01, the last left to Windows 7's `rndiscmp.inf` there. QEMU's `usb-net` (`USB\VID_0525&PID_A4A2`; QEMU 11.1.2 in the RDC models tree at 03e7fe3, `hw/usb/dev-network.c`, `desc_device_net`: device class 02/00/00, configuration value 2 at index 0 with interface 02/02/FF, value 1 at index 1 with ECM 02/06/00) is a device of class 02 with no interface association, and so one device node. An XP reading over rdc-usb-windows's xHCI driver found no line of the INF matching it.

## 2. What the buses give, as modelled

An INF matches an id string. Which descriptor the string was made from is the bus's choice, and the rule relies on it.

- **Windows' own hub and `usbccgp.sys`, default enumeration** (Microsoft, "Enumeration of the composite parent device", "Support for interface collections", "Standard USB identifiers"). A device with one configuration, `bNumInterfaces` above 1 and the device class 0 or EF/02/01 is a composite parent (`USB\DevClass_` ids and `USB\COMPOSITE`), with a function per interface association, else per interface, each with `&MI_nn` ids and that association's or interface's class ids. CDC and WMCDC grouping by union descriptors and a vendor's grouping callback are other paths and are not modelled; neither are audio collections. For a single node the documented rule gives the device's class ids when its device class is not 0, and its interface's when it is. **Observed, apart from that rule:** Windows 2000 and XP over PIIX3 UHCI gave `usb-net`, device class 02/00/00 with first interface 02/02/FF, its interface's ids: 2000 matched `USB\Class_02&SubClass_02`, XP `USB\Class_02&SubClass_02&Prot_FF` ([inf-packages.md](../testing/inf-packages.md)). Two single-node shapes are taken as read: the device class 0 with one interface (the documented rule) and that observed shape, in a configuration with no second alternate-0 descriptor of one interface. Every other single node is unread, and the check tries both its device's and its first interface's ids.
- **`rdcuxhci.sys` as it is** (rdc-usb-windows at 93d98dddb, `src/wdm/rdcu_hcd_pdo.c`, `hcdClassTriple` and `hcdCompositeQueryId`; rdc-usb-core at d3d0edf6, `src/xhci/xhci_func.c`, `XhciFuncSplit`, `XhciFuncId`, `XhciFuncParentId`). A device with two or more interfaces in alternate setting 0 and the device class 0 or EF/02/01 is split, whatever its number of configurations, content security interfaces dropped; the split is refused for an alternate-0 interface number of 32 or more, or more than 16 associations or functions: a `USB\RDCUXHCI_COMPOSITE` parent with hardware ids only, and a function per association, else per interface, with `&MI_nn` ids. A node not split has the device's class ids when its device class is not 0, else its one interface's, else 00/00/00: `USB\Class_02&SubClass_00&Prot_00` for `usb-net`.
- **`rdcuehci.sys` as it is** (rdc-usb-windows at 93d98dddb, `src/wdm/ehci/usbdi.c`, `ClassOf`, `Composite`, `VidPid`; the split's parent at 8ec88e9b9, `src/wdm/ehci/rdcu_ehci_tree.c`, `RdcuEhciNodeId` and `ParentOf`). The same split, under a `USB\RDCUEHCI_COMPOSITE` parent with hardware ids only (with the VID, PID and REV, with the VID and PID, and bare) and no compatible id, and functions with `&MI_nn` ids. A whole node of the device class 0 or EF/02/01 with more than one alternate-0 interface (a device the split refused), the number of configurations not read (`Composite`), has `USB\DevClass_` ids and `USB\COMPOSITE`; any other whole node has the device's class ids when its device class is neither 0 nor EF, else its first interface descriptor's.

That is the gap: behind RDC's own controllers a class-02 RNDIS device with no split is unbound, and so is the RNDIS function of a composite device whose split is refused. A split device's RNDIS function is named by its association or interface on all three, and matches the INF.

## 3. The rule

1. A device is bound to Windows' RNDIS driver only by the class ids of the interface or association its bus names it by: the four above, each with its protocol.
2. No device class line. Of the devices of section 5, the RDC buses as they are give an Arduino Uno (2341:0043) and the Linux gadget's CDC-ECM device (0525:A4A1) `USB\Class_02&SubClass_00&Prot_00`, and an STM32 virtual COM port (0483:5740) `USB\Class_02&SubClass_02&Prot_00`, whatever their CDC-ACM (02/02/01) or ECM (02/06/00) interface; a line for either id would bind Windows' RNDIS driver to them, and that driver does not read the interfaces to refuse them.
3. No hardware id. A VID and PID do not say which configuration a device presents first: a Linux configfs gadget can present ECM first under QEMU's 0525:A4A2, and a hardware-id line would bind the RNDIS driver to it. Every entry of Linux's `rndis_host` device table requires an interface class, and some also name a vendor or product (`drivers/net/usb/rndis_host.c`; named, not read here at a pinned revision).
4. No composite parent's id (`USB\COMPOSITE`, `USB\DevClass_`, `USB\RDCUXHCI_COMPOSITE`).

Considered and not proposed: a hardware-id line for 0525:A4A2 (rule 3); a device-class line with a driver that reads the interfaces and refuses a device that is not RNDIS (Windows' RNDIS driver is Microsoft's, and no RDC driver is in the path).

## 4. What the buses are to give

rdc-usb-windows's bus-id change (`src/wdm/rdcu_usbid.c`, `RdcuUsbIdCdc` and `RdcuUsbIdCompositeIds`, at fbae5f5a0 on its bus-id branch, its record 0251; not yet merged) keeps every bus id of section 2 but two, and only on the NT family. A whole device whose device descriptor is whole (18 bytes or more read, `bLength` 18 or more, type 1), of class 02, and whose configuration is sound (its descriptor chain ends at `wTotalLength`, every interface descriptor 9 bytes or more and numbered below 32, no interface with a second alternate-0 descriptor, as many interface numbers as `bNumInterfaces`) and whose first interface descriptor, whatever its number or alternate setting, is itself of class 02 is named by that interface's class ids; a first interface of another class (a vendor or data interface) keeps the device's. The configuration read differs by bus: `rdcuxhci.sys` reads configuration index 0, while `rdcuehci.sys` reads the configuration it enumerates the device in, which is index 0 unless rdc-usb-core selected a later vendor configuration (`RdcUsbVendorConfig`); a device with ECM at index 0 and a vendor configuration selected is named 02/06/00 by the one and keeps 02/00/00 on the other. And on the NT family `rdcuehci.sys` gives a whole node its `USB\DevClass_` ids and `USB\COMPOSITE` only when its `Composite` test holds (the device class 0 or EF/02/01, more than one alternate-0 interface) and `bNumConfigurations` is 1 (`RdcuUsbIdCompositeIds`); otherwise the node is named by `ClassOf`, whose triple decides whether a line binds it. On Windows 98 SE, ME and an unsure system every id stays as in section 2, and `rdcurnds.inf`, an NT-family INF, is not read there. The check models the NT-family form as `busids-xhci` and `busids-ehci`, and holds the 9x form to the ids of `xhci` and `ehci`. Of the two composites in section 5 whose split is refused, the one-configuration one stays unbound on both buses, and the two-configuration one is bound on EHCI only, by its first interface 02/02/FF. The predictions for the class-02 devices hold only where the configuration the bus reads (index 0 for Windows and `rdcuxhci.sys`, the enumerated one for `rdcuehci.sys`) has a first interface descriptor carrying the triple named: RNDIS first for QEMU's `usb-net` and the Linux gadget, ECM first for the 0525:A4A2 device that must stay unbound.

## 5. How it is checked

`scripts/check-rndisinf.py` holds 21 devices, each a device descriptor and its configurations in index order, the configuration count in the device descriptor and the descriptors in the order a device returns them. Revisions other than QEMU's 0000, and the ids 1234:xxxx, are synthetic. Each device is named five ways (`windows`, `xhci`, `ehci`, `busids-xhci`, `busids-ehci`), and the ids each way are compared with the ids written down for it, as literal strings, before any INF line is matched.

| Device | RNDIS | Bound |
|---|---|---|
| QEMU `usb-net`, RNDIS first (0525:A4A2) | yes | windows (the shape read), busids; not xhci, ehci (the gap) |
| Linux Ethernet gadget, RNDIS first (0525:A4A2; an association descriptor, function class 02/06/00 as `f_rndis.c`'s `rndis_iad_descriptor` has it, ahead of the first interface, 02/02/FF) | yes | windows (the same first interface), busids; not xhci, ehci |
| Phone tethering, association E0/01/03 (18D1:4EE3) | yes | every way |
| Composite, association EF/04/01 | yes | every way; not on 7 (`rndiscmp.inf`) |
| Composite, interface EF/01/01 | yes | every way, 7 included |
| Composite, interface 02/02/FF and no association | yes | every way |
| Class 0, two configurations, RNDIS first | yes | the RDC buses (split); windows unread |
| Split refused, one configuration (interface 32; synthetic) | yes | windows; not xhci, ehci, busids (whole, by the device's class) |
| Split refused, two configurations (interface 32; synthetic) | yes | busids-ehci (no composite ids for two configurations, then its first interface); not xhci or busids-xhci (class 0, two interfaces: 00/00/00), not ehci (composite ids); windows unread |
| Alternate 1 (02/06/00) ahead of alternate 0 (02/02/FF), synthetic | no | none (busids names it by its first interface descriptor) |
| Class 02, vendor interface first (synthetic) | no | none (busids keeps 02/00/00) |
| Class 02, data interface first (synthetic) | no | none (busids keeps 02/00/00) |
| RNDIS with a second alternate-0 descriptor (synthetic, malformed) | yes | windows unread (the shape read is taken only for a configuration with no second alternate-0 descriptor); not the RDC buses, busids included (02/00/00) |
| ECM at index 0, vendor configuration selected on EHCI (synthetic) | no | none (busids: 02/06/00 on xHCI, 02/00/00 on EHCI) |
| Arduino Uno, CDC-ACM | no | none |
| STM32 virtual COM port, CDC-ACM | no | none |
| CDC-ACM, protocol 0 | no | none |
| Linux Ethernet gadget, CDC-ECM (0525:A4A1) | no | none |
| 0525:A4A2 with ECM first | no | none |
| Composite, ECM association 02/06/00 | no | none |
| Composite, ACM association 02/02/01 | no | none |

A device that must stay unbound must stay unbound under both readings of an unread Windows node. The check also holds each install and service section to its directives, each exactly once, Windows 7's `*IfType=6`, `*MediaType=0` and `*PhysicalMediaType=14` among them; it reads section names without case, merges sections of one name as Windows does, and fails any other section, a decorated install or service section among them. `--write-fixtures DIR` writes each device as JSON: `device` and `configurations` as hex bytes, `ids` each way, an unread way as two alternatives.

## 6. Open points

- Question 1441: (a) agree the rule of section 3; (b) agree it with a hardware id allowed for named devices whose configurations are fixed. Recommended: (a), for rule 3's reason.
- The naming of section 4 is rdc-usb-windows's to decide and read; when it lands, the check's `GAP` is emptied and the two class-02 RNDIS devices must be bound under `xhci` and `ehci` too.
- A guest reading: XP SP3 over QEMU xHCI with `rdcuxhci.sys` and `usb-net` in its RNDIS configuration, once the naming of section 4 is in; the device bound by `USB\Class_02&SubClass_02&Prot_FF`, problem code 0, an address by DHCP and a reply from the gateway.
