# Port driver version resources

The storage and UAS PDRs and the serial port driver stub `rdcusrpd.vxd`
use the Win9x version resource record addressed by
`IMAGE_VXD_HEADER.e32_winresoff` and `e32_winreslen` in the Windows 2000
DDK's `winnt.h`. This lets the existing version reader find the resource
without changing the LE loader's tables. The input from the native RC
uses a Win32 resource header and Unicode version blocks. See [Microsoft's
resource file formats](https://learn.microsoft.com/en-us/windows/win32/menurc/resource-file-formats)
and [RESOURCEHEADER](https://learn.microsoft.com/en-us/windows/win32/menurc/resourceheader).

The reference build used Windows 98 DDK `bin16\RC.EXE -r` followed by
`ADRC2VXD.EXE driver.pdr driver.res` under DOSBox-X. A comparison with the
original link showed that the tool changed only the fields at LE + 0xb8
and LE + 0xbc and appended the entire RC16 record. Both file offsets
were unaligned. The record has a 12-byte header with ordinal type 16,
ordinal name 1, memory flags and payload size. The payload uses byte
strings and DWORD alignment relative to its start. Padding between blocks
is excluded from the preceding leaf's length.

| Driver | Resource offset | Resource length | Whole-file SHA-256 |
|---|---:|---:|---|
| `rdcumsio.pdr` | `0x36e7` | 528 | `05a3441b1ab9ba097deb7324e63c7136c76f8bb9ba8a8a5291829b2b8ddc3cf7e` |
| `rdcuasio.pdr` | `0x196d` | 528 | `5c3a7955580bc94fa6345a79e8437749fea8f7eb4dd623953df578778e4b082b` |

At commit `635df9e9`, the native builds used Visual C++ 6.0 (cl 12.00.8804),
the Windows 2000 DDK 5.00.2195 (RC 5.00.2134.1), the combined Windows 98
DDK extraction (build 1998.6), WDK 7.1.0 (7600.16385) for amd64,
and Python 3.14.4. See [Build and test](../build-and-test.md). The following
builds ran with DOSBox-X absent from `PATH`. Each PDR was
byte-identical to its counterpart in the reference build and in
`releases/storage/98-me` or `releases/uas/98-me`.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build-msfe.ps1 -Out out/vxdres/native-msfe
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build-uasfe.ps1 -Out out/vxdres/native-uasfe
python -B scripts/check-image-version.py out/vxdres/native-msfe
python -B scripts/check-image-version.py out/vxdres/native-uasfe
python -B tests/host/test_vxd_version.py
```

## The serial port driver stub

`scripts/build-srfe.ps1` links `rdcusrpd.vxd`, runs its LE checks (layout,
the DDB in object 2, the 0400h stamps, `'Prev'` in `DDB_Prev`, the service
list), keeps the linked file as `rdcusrpd.le`, compiles `src/class/serial/rdcusrpd.rc` and
attaches it with `scripts/vxd-version.py`, then runs the same LE checks on
the result. `scripts/check-image-version.py` then reads both x86 images of
the build. Two altered copies must fail that check: the stub as linked, with
no resource (the fault the release package reported before this step), and
the stub with one bit of the fixed `FileVersion` changed. The resource is
appended after the last page, so the linked bytes are unchanged apart from
the eight bytes at LE + 0xb8: `rdcusrpd.le` is byte-identical to the stub
built without the resource.
