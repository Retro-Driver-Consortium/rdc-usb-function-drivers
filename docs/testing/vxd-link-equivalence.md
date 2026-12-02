# Storage and UAS VxD link equivalence

Host readings for [record 0080](../design/0080-vxd-links-without-ignored-warnings.md).
The comparison starts at source baseline `e9d3579a`. The image version
fields in these builds read 0.1.1.0.

## Link and image checks

Run `build-msbv.ps1`, `build-msfe.ps1` and `build-uasfe.ps1` with MSVC 6.0
and LINK 6.00.8447. Run the PDR builds both ordinarily and with `-LogE9`.
All five links gave zero warnings in each of two output folders. Map,
LE header, module name, export and import checks passed. The companion
WDM builds passed their PE header and import checks, including the two
Windows 98 import floors and the storage check against all 61 imports
supplied by WINWDM.386.

Relinking the five baseline object sets without the ignores produced
three LNK4078 diagnostics each. The four PDR links also gave one
LNK4070 each. With the split classes and matching output name, LINK
6.00.8447 gave two LNK4212 diagnostics per link without the section
flags, and zero with them. LINK 5.12 gave zero with the split classes
and no flags override. DUMPBIN /headers read 18 COFF inputs across the
five builds and found neither of the unused locked segment names.

The old image used one 2045h object. Each new map puts .text in object
1, .bss followed by .data in object 2, and .rdata in object 3. The
object flags read 2045h, 2047h and 2045h. The four mapped sections
are byte-identical, including the zero-filled .bss. Each public name
and both ends of each LE fixup agree by section and offset. Fixups
that straddle a page are counted once.

| Image (both PDR flavours) | .text bytes | .bss bytes | .data bytes | .rdata bytes | Map publics | LE fixups |
|---|---:|---:|---:|---:|---:|---:|
| RDCUMSBV.VXD | 11336 | 7460 | 80 | 1195 | 169 | 292 |
| rdcumsio.pdr | 9263 | 172 | 136 | 337 | 71 | 88 |
| rdcuasio.pdr | 2051 | 68 | 136 | 100 | 14 | 26 |

The resident and non-resident names agree. Ordinal 1 resolves to
_RDCUMSBV_DDB at .data+0 for the boot probe and _RDCUMSIO_DDB at
.data+38h for both PDRs. DDB names match their modules, version
bytes read 0 and 1, and init order is 15000000h for the boot probe
and 80000000h for each PDR. The DDB control fixups target
_BvControlEntry@0 or _IoControlEntry@0 at .text+0. LE module flags
are 28000h (static) or 38000h (dynamic). SDK and DDK read 0400h.

Each PDR's 528-byte Win16 version resource is byte-identical to its
baseline. The converter appends it at EOF and changes only the LE
version offset and length. The split grows the loader and fixup tables, which still fit before
the data pages at file offset 1000h. The new object boundaries add
page padding and change the last-page length. The boot, storage and
UAS images grow by 576, 668 and 812 bytes respectively. The second
output folder reproduced the new SHA-256 values in
[record 0080](../design/0080-vxd-links-without-ignored-warnings.md#readings)
for all five outputs. Each PDR gives the same hash with and without
`-LogE9`.

The WDM .sys comparisons cover x86 and amd64 for both builds and both
flavours. All eight pairs differ only in the PE COFF timestamp and the
PE checksum produced by /RELEASE. The sections, resources and all
other bytes match. The WDM link commands are unchanged.

## Host tests

- `tests/host/test-vxd-link.ps1` accepts the three-object layout and
  catches five planted faults, including a LINK warning and an extra
  map segment. The warning leaves no image, import library or export file.
- `tests/host/test_vxd_version.py` passes five tests, including a
  three-object LE fixture.
- `check-image-version.py` accepts all twelve built PDR and WDM
  images. Its self-test accepts 18 fixtures and catches 29 faults.
- test-msbv.ps1 passes 160 checks on each of MSVC 6.0 unoptimized,
  MSVC 6.0 optimized, Open Watcom 2 and WDK 7.1 amd64. It catches all
  110 altered copies.
- The class rig's host self-test reports 6461 passing checks and zero failures.
- The text, lists and suites checks pass. The lists check counts 74
  ticked tasks. The suites self-test passes 38 cases.

## Guest readings

Each case below is a single QEMU emulator reading with TCG. The rig was
`tests/guests/winwdm/run_clswdm.py wdm` at commit
`777a81fe`. An untracked wrapper outside the repository staged
`RDCUMSIO.PDR` and the msprobe child INF for `msc2`, as the stock
`rtsx` case does, and checked that the `RDCUMS\GenDisk` child started.

The recorded `RDCUMSC.SYS` and `RDCUAS.SYS` hashes are from the
`-LogE9` builds at `777a81fe` and do not reproduce from later heads.
The three-object VxD and PDR images are byte-identical at this branch's head.

### Windows 98 Second Edition and Windows ME

The Windows ME runs used the same cases and images as the Windows 98 SE
runs. Only the guest system and base image differed. The Windows ME base
image SHA-256 was
`4578c938fb42e9732727039984d4c86ac80d044517e2d1b5afd4a5787749b7b2`.

| Case | Image | SHA-256 |
|---|---|---|
| `msc2` | `RDCUMSBV.VXD` | `1f01ba4ed22d80d002dc8a560bb8b519b040a2226f60e00c58e32d0f2447eafa` |
| `msc2` | `RDCUMSIO.PDR` | `9971c2e9531090ed81f052633d8c6677b2fcc01d0b333dac36029d5b122a7dc4` |
| `msc2` | `RDCUMSC.SYS` | `9a083bbbfbae882bad8ee226a03ef2f5f4b09ce1862215e05b53dd3291056ed9` |
| `uasbig` | `RDCUASIO.PDR` | `5e6c01b3815f3c64ed3d0253994d70992cd0b8a2287ad91eedc54ca1c605d3c7` |
| `uasbig` | `RDCUAS.SYS` | `c8af3c65cec21c6d44ee6e83cc52a4a712b6e8e4f8b61ccaa15e4bc42eea0b53` |
| `uasbig` | `rdcuxhci.sys` | `bfbf7a92453066983f933753d196542b359ac1ee95532b7e04bde017f5a5a506` |

- **Windows 98 SE storage, `msc2` on UHCI with `--msbv` and
  `--log-e9`.** The rig wrote `device=rdcumsbv.vxd` under `[386Enh]` in SYSTEM.INI.
  The `rdcumsbv` log showed `sys-critical-init`, `device-init`,
  `scan-begin` and `scan` lines, a `hooked` line with `int13=yes`, and
  `init-complete`. Both `RDCUMS\GENDISK` children started with problem
  0. The `rdcumsis` log showed `IOP answered 16` for units 0 and 1.
  The write and read checks on `H:` both reported PASS. After the reading
  had ended, the guest was still on 60 s and 300 s after its `POWEROFF`
  line (CPL 0, HLT 0). The rig then ended the boot.
- **Windows 98 SE UAS, `uasbig` on xHCI with `--log-e9`.**
  The controller driver was `rdcuxhci.sys` from the rdc-usb-windows
  package. The first attempt failed while the rig installed a reduced
  controller package, before any driver of this change was loaded.
  The rerun with the full package
  passed. The `rdcuasfd` log showed `UAS engine bound` for
  one unit with streams. The `RDCUUAS\IOSDISK` child started with
  problem 0. The 1 MiB copy and compare on `E:` reported PASS. QEMU
  recorded 188 UAS commands.

- **Windows ME storage, `msc2` on UHCI with the probe VxD.** The
  `rdcumsbv` log showed `device-init` and a `hooked` line with
  `int13=yes`. Both `RDCUMS\GENDISK` children started with problem 0.
  The write and read checks on `H:` both reported PASS. The guest
  powered off normally.
- **Windows ME UAS, `uasbig` on xHCI.** The `RDCUUAS\IOSDISK` child
  started with problem 0. The 1 MiB compare on `E:` reported PASS.
  After the reading had ended, the guest was still on 60 s after its
  `POWEROFF` line. The boot then ended.

### Windows 98 SE single-object control

The control repeated `msc2` on UHCI with the probe VxD and the Windows
98 SE base image (SHA-256
`4fe54dfbb5df04cf8f3968e4a68a8279a503840b9df7f5c424ef1513d6e1c3c9`).
It used the earlier single-object images and the same `RDCUMSC.SYS`
listed above.

| Image | SHA-256 |
|---|---|
| `RDCUMSIO.PDR` | `9c5a3456038b379b08d6747ff9da806f9b99be5c965807237d0cf86c1bbdb1c8` |
| `RDCUMSBV.VXD` | `1439a729cbea8a885973bc75ea9b8a2bd0978e39918c37b7fded82eb009881db` |

The probe logged `device-init` and a `hooked` line with `int13=yes`.
Both `RDCUMS\GENDISK` children started with problem 0, and the write
and read checks on `H:` both reported PASS. After the reading ended,
the guest was still on 60 s and 300 s after its `POWEROFF` line.
Both runs sampled CPL 0 and HLT 0, with the same VMM addresses among
the samples: `C000A700`, `C000A882`, `C000A4D8` and `C0003621`.
The stall occurred with both layouts, ruling out the object layout
as its cause in this comparison.
