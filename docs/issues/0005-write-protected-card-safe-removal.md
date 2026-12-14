# Issue 0005. Safely Remove can fail after a refused write to a write-protected card or stick

**Status** OPEN with RDC USB storage (`rdcumsc.sys`) and, on Windows 98 SE
and ME, RDC UAS (`rdcuas.sys`). On Windows 2000 and later `rdcuas.sys` sends
the writes of Windows' own disk drivers straight to the UAS engine, does not
keep the mark, and is not affected. While the drive keeps refusing its cache flush, Safely
Remove and `RDCUTR32 /eject` report a failure and unplugging the drive is
the way out. A SYNCHRONIZE CACHE that succeeds clears the condition.

## Observations

- Since release 0.1.7.0 the storage driver marks a unit as holding unflushed
  data when a write-class command is issued to it, not when it succeeds
  ([record 0103](../design/0103-storage-dirty-on-write-issue.md)). A command
  that failed, and that the driver cannot show to have written nothing,
  leaves the mark set. The following SYNCHRONIZE CACHE, which a
  write-protected medium refuses with DATA PROTECT, then fails, and so does
  Safely Remove, which runs the same flush.
- The driver cannot show that nothing was written when the reader (Bulk-Only,
  CBI or UAS) took the write's data before refusing, reported only a
  partial residue or counts it cannot trust, or answered with deferred,
  truncated or incomplete sense. A Bulk-Only reader whose residue the driver
  has already seen to be wrong is also affected. A CBI reader can truthfully
  report zero bytes after accepting the command block and stalling its data
  stage; it is marked all the same.
- A write-class command with no data stage (FORMAT UNIT, ERASE, REASSIGN
  BLOCKS, WRITE LONG, WRITE SAME without data, SANITIZE) that was sent and failed
  leaves the mark, on Bulk-Only, CBI and UAS, even when the medium refused it
  at once, because there is no data transfer to show that nothing changed.
  The commands are FORMAT UNIT without a parameter list, WRITE SAME with
  NDOB, UNMAP or ANCHOR set, ERASE, SANITIZE other than OVERWRITE, and WRITE
  LONG with WR_UNCOR set. REASSIGN BLOCKS and WRITE LONG without WR_UNCOR
  count as having no data only when they are sent without a buffer.
- A refusal that follows an earlier write that is still marked does not clear
  the mark. The mark is cleared only by a SYNCHRONIZE CACHE that succeeds. A flush
  that the write-protected medium keeps refusing leaves it set.
- A Bulk-Only write that transferred nothing, with a valid status that says
  failed with the whole length as residue, from a reader not marked as giving
  bogus residues, and complete current DATA PROTECT sense, is a proved
  refusal and nothing stays marked. A write that was never sent also leaves
  nothing marked.

## Decision

The maintainers decided to keep the safe direction and not to trust a
write-protect report taken earlier as proof about a later write ("Drop WP
exception, trust CSW"): a medium can change its protection between a check
and a write, so a write that may have moved data stays marked whatever the
medium's protection state (record 0103).

## Workaround

Unplug the drive once Windows has finished with it.
