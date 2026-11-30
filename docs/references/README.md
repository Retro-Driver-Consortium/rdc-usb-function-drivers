# references

Specifications and other third-party documents are not tracked (`AGENTS.md`, "Third-party material and provenance"). This file records where to fetch each one: filename, version, SHA-256, URL. The documents recorded so far are in the table below.

The class specifications the cores are written to (USB Mass Storage Class Bulk-Only Transport, USB Attached SCSI, the SCSI and MMC command sets, Device Class Definition for HID and its usage tables, USB Audio 1.0 and 2.0, USB MIDI, USB Video Class, CDC and its subclasses, the printer class) are recorded here, each with its SHA-256, when a record first cites a section of it.

Install media, driver kits and toolchains are listed once, in rdc-usb-windows's `docs/media-and-kits.md` (maintainers: "One list here, pointers elsewhere"), with their SHA-256 in its `docs/references/README.md` and `tools/README.md`. They are not repeated here.

To check a copy: `sha256sum <file>`, or `certutil -hashfile <file> SHA256`.

| Document | File | SHA-256 | Where |
|---|---|---|---|
| Universal Serial Bus Class Definitions for Communications Devices, Revision 1.2 (Errata 1) | `CDC120-20101103-track.pdf` | `38b18b25509dcc906b8dda2b1ac50e1997836f02ed629ad45205d21fe8342f8a` | In `CDC1.2_WMC1.1_012011.zip` (SHA-256 `b04dd332a4c12d296c25efcf70f088eb3f44a2304aab7e659f28f5601969856e`), https://www.usb.org/sites/default/files/CDC1.2_WMC1.1_012011.zip, folder `CDC1.2_WMC1.1/usbcdc12`; first cited by record 0039 |
| Universal Serial Bus Communications Class Subclass Specification for Ethernet Control Model Devices, Revision 1.2 | `ECM120.pdf` | `15c375ee1a846ac8ed735daf882ffe3adc8c0f0178ec56a41d45b74429b7e66d` | The same archive and folder; first cited by record 0039 |
