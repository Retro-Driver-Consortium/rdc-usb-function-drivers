# Issue 0006. The NT virtual SCSI port can release a kept transfer's buffer

**Status** OPEN on Windows NT 3.1 to 4.0 with the RDC USB storage driver
(`rdcumsc.sys`) and its virtual SCSI port.

## Observations

- Found by reading the source. It is older than the
  change it was found with.
  No occurrence has been observed on a machine or in a guest.
- The port passes the request's data address to the storage core.
  `AwFillBulk` in the adapter over URBs places that address in
  `TransferBuffer`. When the stack never hands back a data transfer,
  `SlotToUnit` maps `RDCUMS_S_KEPT` to `SRBST_ERROR` and the port
  completes the request. Its data buffer can then be released or
  reused while the layer below still holds the address. A later
  access through that address can read or corrupt reused memory.

- The slot layer's own partition reads in `rdcumssl.c` have the same
  buffer lifetime problem. `SlotScan` passes its single static
  `SlBuf` to the partition and signature readers, which pass it
  through `SlotRead` to `ReadBlocks`. `ReadBlocks` supplies it as
  `q.Data` and treats `RDCUMS_S_KEPT` as a failed read without
  preserving the buffer. A scan of the next unit can reuse
  `SlBuf` while the kept transfer still holds its address.

## Fix

Give each transfer a nonpaged bounce block owned by the port or
slot layer, including the slot layer's partition and signature reads.
Copy outbound data into the block before submission. Copy returned
inbound data back before completing the request or using the slot
layer's read result. Leave the block allocated on a kept answer.
