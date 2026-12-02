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
