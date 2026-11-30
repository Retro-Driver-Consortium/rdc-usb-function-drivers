# src/test

The test set (design record 0015; roadmap task 0.12; questions 227 to 230): drivers used to test, each put here by a recorded decision for a reading that no other driver of this project or of Windows allows, taken whole (or written here, where a decision of the maintainers says so: `net/rdcutnet`), and leaving when that reading has another way. rdc-usb-windows's installer copies a member on the systems it is for and never stages or binds it. A member is never the driver this project offers for a device kind, and no driver of another set builds from its files.

| Member | Systems | The reading it serves | When it leaves |
|---|---|---|---|
| `audio/uac1`: `rdcuuac1.sys`, `rdcuuac1.inf`, USB Audio Class 1.0, from usb-wdm-free's `uac1` 0.1.2.0 | Windows 98 Second Edition only | USB audio in QEMU: Windows 98 SE's own `usbaudio.sys` stops the system on QEMU's `usb-audio` (rdc-usb-windows's issue 0019) | When the class set's WDM audio driver has played QEMU's `usb-audio` on 98 SE under rdc-usb-windows's driver, recorded there, or when the maintainers say (question 236) |
| `net/rdcutnet`: `rdcutnet.sys`, `rdcutnet.inf`, a CDC-ECM NDIS 5.0 miniport with the WDM lower edge, written here (record 0039, section 7; question 717's answer, maintainers: "Pack drivers over our stack (Recommended)"), not taken whole; bound only to QEMU's `usb-net` (question 724) | Windows 2000 (the control), and Windows NT 3.1 to 4.0 and Windows 95 on rdc-winwdm's NDIS 5 host | The path a USB miniport of the separate network pack takes over this project's stack (rdc-usb-windows task 25.6); this repository ships no USB network driver (question 472) | When a pack driver has been read over that path on each of those systems, recorded in rdc-usb-windows, or when the maintainers say |

`audio/common` holds the shared files `uac1` builds; they move into the class set's audio folder with `uac2` (question 232; task 7.5).

`net/rdcutnet` is never staged, shipped or copied by rdc-usb-windows's installer; the readings install it. Built by `scripts/build-tnet.ps1` (MSVC 6.0 and the Windows 2000 DDK, x86, its imports held to `scripts/imports/rdcutnet.imports` and `scripts/imports/usbndis5.measure`); host test of its part with no system header `scripts/test-tnet.ps1`.

Built by `scripts/build-test.ps1` (MSVC 6.0 and the Windows 2000 DDK, x86); host test `scripts/test-uac1.ps1`; arrived by `scripts/arrival-test-uac1`, whose range map is where a change to a file here is made. Source file names are the source's (question 233). Below their head comments the files cite usb-wdm-free's `docs/design/uac2.md` and its sections by number: that is usb-wdm-free's document, read at commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b`, not one of this repository's.

Settings: `docs/using/uac1-test-driver.md`. Known issues: `docs/issues/test-uac1-known-issues.md`. The readme that goes to the user beside the driver: `audio/uac1/README.TXT`, with wording approved by the maintainers (roadmap question 1333).
