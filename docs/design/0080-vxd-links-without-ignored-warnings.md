# 0080 - Link the storage and UAS VxDs without ignored warnings

**Status: Agreed** under the maintainers' blanket decision,
an independent review agreeing.

The release cut requires warning-free links (maintainers). Keep MSVC 6.0
CL, its compiler flags, and LINK 6.00.8447. Keep the driver sources,
published names, static or dynamic loading, DDB at ordinal 1, version
resources and existing checks.

## Why the links warn

DUMPBIN /headers reads .text (60000020h), .data (C0000040h), .bss
(C0000080h) and .rdata (40000040h) in the COFF inputs, with the COFF
alignment and COMDAT bits accounted for. The latter holds /GF strings.
Both .bss and .rdata have nonzero sizes in all three drivers.
LINK /VXD names these segments _TEXT, _DATA, _BSS and CONST. Putting
all four in CLASS 'LCODE' gives one 2045h object and three LNK4078
diagnostics for the attribute differences. Combining CONST with either
_DATA or _TEXT also gives LNK4078.

The generated export file names the output <MODULE>.VXD. Linking the
PDRs to .le gives LNK4070. The boot probe already links as RDCUMSBV.VXD.

## The layout and checks

Place _TEXT in LCODE, _DATA and _BSS in LDATA, and CONST in LCONST.
Keep all three preloaded and nondiscardable. Use /SECTION:LDATA_vxdpn,ERW
and /SECTION:LCONST_vxdpn,ER to give the LE objects flags 2045h, 2047h
and 2045h. LINK 6 gives LNK4212 for non-executable objects (2043h or
2041h) even with LDATA, PDATA, SDATA, ICODE, SCODE or PCODE as their
class. The old object was read/execute and the VMM wrote to it. The new
data object records write permission and retains execute permission.
LINK 6.00 warns that a non-executable VxD object may not load, and the
guest readings show the R W X data object (2047h) loading on Windows 98 SE
and Windows ME.
DUMPBIN found no _LTEXT or _LDATA in the five builds. Remove both
declarations.

Link the port drivers as RDCUMSIO.VXD and RDCUASIO.VXD and move each
checked image to its .le name. The version step appends its resource
at the end and updates only the LE version-resource offset and length.
Reject any linker warning and require the map and LE object table to
show exactly the expected segments and flags.

A single object with these COFF attributes requires suppression. The
Windows 98 DDK's LINK 5.12 produces 2045h, 2043h and 2041h with the
split classes and no /SECTION overrides. This change keeps LINK 6.

## The Windows boot driver build

In rdc-usb-windows 0.1.2.0, scripts/build-msbv-own.ps1 links this
repository's rdcumsbv.def with /IGNORE:4078,4070. When its class pin
includes the split layout, the existing link command will emit LNK4212
and produce objects with flags 2043h and 2041h. Its link needs
/SECTION:LDATA_vxdpn,ERW and /SECTION:LCONST_vxdpn,ER and must drop
/IGNORE. Apply the same warning, map and LE object checks, adapting the
layout checks for any extra sections from its core objects. That change
belongs in rdc-usb-windows under its own record.

## xHCI98 3.6.0.0

xHCI98 has no storage PDR, UAS PDR or boot VxD of its own. Its UAS
driver in src/uas is WDM. Both VxDs link with LINK 5.12, one CLASS
'LCODE', and /IGNORE:4033 /IGNORE:4078 /IGNORE:4039 /IGNORE:4070.
They suppress the warnings.

- src/vsd/build.cmd, line 89, SHA-256
  `9e1166ba6736e20187ed0340bd521189a8d2679d820ecbbaa3163aed6fa40680`,
  blob `dd3516118c4fd876d33a1af4860c970b719f1d8d`.
- src/pfw/build.cmd, line 85, SHA-256
  `f2eab0037748e4b3c90da74418b371b6dce3f3062210f31af65c7e09a516203d`,
  blob `ec4c36478156c123ce58e767626c767164886f61`.

## Readings

Compare sections modulo LE fixups, map publics, normalized fixups, LE
names and fields, entry and DDB, and PDR version resources for all five
builds against 0.1.2.0. Check the companion WDM binaries and rebuild in
another folder for the published VxD and PDR hashes. Run the host tests
and repository checks.
See the [Windows 98 SE and ME guest readings and the single-object control](../testing/vxd-link-equivalence.md#guest-readings).

The host comparison found equal section bytes, map publics, normalized
fixups, DDBs and resources. A second build reproduced each new hash.
See [the host readings](../testing/vxd-link-equivalence.md).

| Image | Old bytes | Old SHA-256 | New bytes | New SHA-256 |
|---|---:|---|---:|---|
| RDCUMSBV.VXD | 24229 | `1439a729cbea8a885973bc75ea9b8a2bd0978e39918c37b7fded82eb009881db` | 24805 | `1f01ba4ed22d80d002dc8a560bb8b519b040a2226f60e00c58e32d0f2447eafa` |
| rdcumsio.pdr | 14583 | `9c5a3456038b379b08d6747ff9da806f9b99be5c965807237d0cf86c1bbdb1c8` | 15251 | `9971c2e9531090ed81f052633d8c6677b2fcc01d0b333dac36029d5b122a7dc4` |
| rdcumsio.pdr -LogE9 | 14583 | `9c5a3456038b379b08d6747ff9da806f9b99be5c965807237d0cf86c1bbdb1c8` | 15251 | `9971c2e9531090ed81f052633d8c6677b2fcc01d0b333dac36029d5b122a7dc4` |
| rdcuasio.pdr | 7037 | `5c3a7955580bc94fa6345a79e8437749fea8f7eb4dd623953df578778e4b082b` | 7849 | `5e6c01b3815f3c64ed3d0253994d70992cd0b8a2287ad91eedc54ca1c605d3c7` |
| rdcuasio.pdr -LogE9 | 7037 | `5c3a7955580bc94fa6345a79e8437749fea8f7eb4dd623953df578778e4b082b` | 7849 | `5e6c01b3815f3c64ed3d0253994d70992cd0b8a2287ad91eedc54ca1c605d3c7` |
