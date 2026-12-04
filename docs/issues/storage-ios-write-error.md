# IOS disk write error during sustained I/O

A field report on a ThinkPad P14s Gen 1 with Windows 98 SE and RDC
0.1.1.0 saw "Disk Write Error: Unable to write to disk in drive D:"
during CrystalDiskMark 2.2 on a UAS Transcend StoreJet (174C:5106).
The benchmark then reported a read error. The driver still served
the disk afterwards. The supplied bus reading showed depth one
and no failed command, timeout or reset for the StoreJet.

The Windows repository's issue 0061 reports a similar screen during
a first Bulk-Only write. The symptom alone does not identify which
IOS answer caused either report.

[Record 0079](../design/0079-ios-storage-recovery.md) addresses four
weak points in the shared IOS side. The host cases establish how
it handles the injected outcomes. The real-device cause and the
result of a rerun on that device are open.

## Later finding: the same symptom has a second cause, fixed in 0.1.3.0

The 0.1.2.0 field reports of a UAS freeze on the same StoreJet
(ASMedia 174C:5106) and on an SM2320 drive (090C:2320) ended in the
same "Disk Write Error" screen when the drive was unplugged. The
diagnosis found that the Windows 98 SE and ME storage-unit worker
thread stops being scheduled under UAS write load, so a request is
never launched and IOS times it out. This is not one of the four
weak points of record 0079, and it is likely the cause of the
0.1.1.0 report above (not proven for that build).
[Record 0089](../design/0089-uas-own-ios-async-data-path.md) fixes
it in 0.1.3.0 (commit 2b170169): on Windows 98 SE and ME, UAS disk
reads and writes are submitted and completed from the calldown DPC
through a non-blocking bridge, with no worker thread in the hot path.
A real ThinkPad P14s Gen 1 run of CrystalDiskMark on the SM2320 drive
finished with no freeze and no errors, and the emulator reproduction
is cured; Windows ME proof is owed. See the test record
[uas-own-ios-async](../testing/uas-own-ios-async.md) and the Windows
repository's issue 0075.
