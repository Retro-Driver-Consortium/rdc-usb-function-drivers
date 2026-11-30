# 0064. Windows 95 StoreJet probe completion

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

**Status** Proposed. Read in a Windows 95 OSR2 guest on QEMU's xHCI
with the StoreJet model. See [the single emulator reading](../testing/storage-uas-path.md#windows-95-osr2).

The Windows 95 StoreJet batch reached its pre-launch marker but the run
produced no COM1 output. IOS had already mounted the drive and completed
reads. The rig needs evidence from both sides of the helper launch.

STRUN.BAT records each attempt on C:, then uses START /W to wait for the
Win32 helper. It records the batch outcome after START returns. Success
requires the helper's final success line. Only success suppresses a
later attempt. Before retrying, the batch clears the previous helper
status and batch outcome.

RST95.EXE records entry before opening COM1 and flushes its local status
as it progresses. It records a failed open, a failed write, or a short
write separately. A failed or short write returns failure. If the COM1
open fails and `PROBE.LOG` can be opened, the helper returns the probe's
outcome. If neither channel can be opened, the helper records
`com1-open-failed` and returns failure. It records its final
outcome on C:. The host collects these files from the closed boot
overlay. The UAS check still requires COM1 markers and compares the file
recovered from the USB image. The driver, installer and BOT test path
keep their existing behavior.

Check the helper with fake Win32 APIs and the batch on the rig's
generated media. Read attempt and completion states back from a FAT16
fixture. Run the storage checks and the rig's host self-tests. The
Windows 95 OSR2 xHCI rerun checked the actual launch, COM1 output and
drive-letter read/write with the StoreJet QEMU model.

## COM1 output on the OSR2 base

The rerun recorded helper entry and an exclusive COM1 open failure. The
boot hive has no COM1 registration or serial port devnode. DOS writes to
the same emulated UART in the BOT leg. The StoreJet batch touches COM1
only after the helper has returned, when it can relay the helper's log.

The helper tries the Win32 open up to six times, one second apart. It
records the first and, if exhausted, the last Win32 error. If the open
stays unavailable it writes the same probe lines to C:\ST\PROBE.LOG.
The batch clears any previous log before launch, records its outcome,
and sends the new log to COM1 through DOS after START /W returns. The
host still requires the COM1 markers and USB image readback. The BOT
leg keeps its own batch and transport. The helper fakes cover retry,
exhaustion and relay, and the rig checks the batch order and recovered
status on host-built media.
