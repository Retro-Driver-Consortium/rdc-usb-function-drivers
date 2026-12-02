# Windows 98 SE Bulk-Only first writes after hot-plug

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

These QEMU emulator readings complete the Bulk-Only first-write proof
for the IOS storage recovery change merged in rdc-usb-function-drivers
0.1.2.0 at `777a81fe`. The maintainers decided to merge fix3 on the
initial readings and finish the proof afterwards (maintainers). See
[design record 0079](../design/0079-ios-storage-recovery.md) and the
[initial IOS storage recovery readings](ios-storage-recovery.md#bulk-only-first-writes-after-a-fresh-plug).

## Shipped baseline

On Windows 98 SE the first write to a Bulk-Only stick after a fresh
hot-plug mount could produce IOS's "Disk Write Error". The genuine
0.1.1.0 package reproduced it in `stor1w-r5b.stor1w.ehci-fw-two`.
Six of 32 per-stick rows failed across plug cycles 13, 14 and 16. The
rig charged the error screen to both rows in each of those cycles.
Stick S1's host readback was unreadable in cycle 13 and mismatched in
cycles 14 and 16. The other 26 rows passed.

## Proof images

The rig repacked the 0.1.1.0 Windows 98 and later release ZIP with the
ordinary x86 builds of `rdcumsc.sys` and `rdcumsio.pdr` from
rdc-usb-function-drivers 0.1.2.0 commit `777a81fe`. The storage
sources were unchanged through `4c872cba`. Compared with the earlier
fix3 image, the proof `rdcumsc.sys` differs only in six bytes in the
PE timestamp and checksum fields. The PDR is byte-identical.
The controller images came from the genuine ZIP.

All four counted jobs reported the same proof ZIP, controller, storage
and E0HELP hashes. The XP job staged the same package and used the
shipped `rdcuxhci.sys` with the inbox `USBSTOR` driver, so it supplies
a regression control for the first-write scenario on that stack.

| Artifact | SHA-256 |
|---|---|
| Proof ZIP used by all four counted jobs | `ac73b16c492fe41e4039746bb266cc24316780fb7030e404b6abaff0d02016d9` |
| Genuine 0.1.1.0 source and baseline ZIP | `0eb34916d63ac771760bbc887beb4ae937c661ec022339acaea21bd6ec4b2d6d` |
| Proof `rdcumsc.sys` | `c18934dfedc8ca338acacac5e8640a54e162ece140831bcd4e98978aa8b8378b` |
| Proof and fix3 `rdcumsio.pdr` | `9c5a3456038b379b08d6747ff9da806f9b99be5c965807237d0cf86c1bbdb1c8` |
| Shipped `rdcuehci.sys` | `8aa15144f789af523e60393b17b991e74d70c71a64111c0d2a2eb1bd9b0b3565` |
| Shipped `rdcuxhci.sys` | `f3c856b676dad5c5157e843b2d894409d72005e17fbb164f17bdcd6f811da785` |
| `E0HELP.EXE` | `7e17892c629111e71251bab59337fc267b9d314be89b4e80f8cc1cfa881735ff` |
| Earlier ordinary fix3 `rdcumsc.sys` | `270c097fb2ae808c3a5eed353944771cb568145db64d291fe36ed7475208b466` |
| Earlier ordinary fix3 ZIP | `9a9ed4b6b6d597c0bf7112c25045ea1b085b8ae2391bc0cee7dda6c3c10ac2d9` |

## Counted emulator readings

Each job below is a single emulator reading with sixteen single-stick
cycles. For each cycle the rig hot-plugged the stick, began the copy
as soon as the guest found the mounted drive, then ejected or unplugged
the stick and checked the copied file on the host. Every counted row
passed with matching readback, an empty message-box list and no
"Disk Write Error". The xHCI leg on Windows 98 SE used forced unplug.

| Guest and controller | Guest queue job ID | Counted boot | Result | Archived `result.json` SHA-256 |
|---|---|---|---|---|
| Windows 98 SE, EHCI | `stor1w-r7p.stor1w.ehci-fw` | `hubs-retry` | 16/16 PASS | `1d2a5c25ad681c7005c684aa74ae8171fefa6801e69e70b249a1507a08fccb9c` |
| Windows 98 SE, EHCI | `stor1w-r8q.stor1w.ehci-fw` | `hubs-retry` | 16/16 PASS | `f049c29098d90e6b6bf3f3121fc9fe2c5abd8d8e3cc0245c2ffab687fe77a195` |
| Windows 98 SE, xHCI | `stor1w-r8r.stor1w.xhci-fw` | `hubs-retry` | 16/16 PASS | `7885f92c4ab59d20262ef8f05d7be1bbdcdcf4b1e64d06c37155ca417b933d12` |
| Windows XP, xHCI with inbox USBSTOR | `stor1w-r8q.stor1w.xp-ours` | `hubs` | 16/16 PASS | `68ca60fbf1b944cfd1d4ca65492a3b529e2f8f8d151fe8c2b063bb86f74a8043` |

The counting rule excludes a leg if its counted boot has any
`stall_forensics.episodes` or reports `heartbeat_liveness_ok=false`.
The archived `result.json` files show good heartbeat liveness and no
stall episodes for each counted boot. On Windows 98 SE the first
`hubs` boot ended in a guest reset and missed the helper liveness
bands. The counted writes ran on `hubs-retry`, which shut down cleanly.

The merged-image readings supplied 32 passing EHCI writes against the
28 owed, and 16 passing xHCI writes against the 16 owed. The XP
control rerun supplied 16 passing writes. The earlier ordinary fix3
readings are supplementary. In round `stor1w-r5p`, `xhci-fw-two`
passed 32/32, `ehci-fw` passed 16/16, and `ehci-fw-two` passed
the four writes completed before the rig stopped.

## Rig exclusions and open reading

The `ehci-fw-two` and `xhci-fw-two` legs in rounds `stor1w-r7p`
(proof) and `stor1w-r7b` (shipped baseline) lost both paired-worker
copy receipts on the first cycle. The heartbeat continued during the
missing receipts, and the USB traces showed no first-write payload.
The runner recorded a roughly 120 s host receipt gap during QMP
teardown and failed heartbeat liveness on `hubs-retry`. The paired
SDRUN worker/output path is the suspected source of the missing
receipts. The four legs supply evidence of a rig fault and contributed
zero first-write results.

Job `stor1w-r8q.stor1w.xhci-fw` stopped in setup when the rig could
not confirm the Run dialog as the typing target. It contributed zero
writes. The rerun `stor1w-r8r.stor1w.xhci-fw` passed as recorded above.

The two-stick paired-copy limitation remains an open rig item.
The rig12 and rig13 paired-worker and teardown changes passed host
checks. A live Windows 98 SE paired-copy reading with those changes
is still owed.
